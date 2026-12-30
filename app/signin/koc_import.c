#include "koc_import.h"
#include "koc_page.h"
#include "../native/ps5log/ps5log_ps5_net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int sceNetInit(void);
int sceNetBind(int, const struct sockaddr *, socklen_t);
int sceNetListen(int, int);
int sceNetAccept(int, struct sockaddr *, socklen_t *);
int sceNetGetsockname(int, struct sockaddr *, socklen_t *);
int sceNetRecv(int, void *, size_t, int);

/* The page sends a file in pieces and asks where to go on, so a lost connection costs one piece at most. */
enum { BLOCK = 1 << 20, HEAD = 8192, PIECE_MAX = 64 << 20, STALL_MS = 20000, WAITING = 8, QUIET_MS = 10000, GONE_MS = 8000 };

static struct {
    pthread_t thread; int started, listener;
    atomic_int stop;
    KocDrive drive;
    char folder[KOC_FOLDER];
    uint64_t since, counted, last;  /* for the rate; when a file last moved */
    char stuck[120];                /* why the drive can't be used */
    int seen[KOC_FILES];            /* this file was already looked at since the start */
    KocImport status;
} server;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }

static void tell(int bad, const char *text) { pthread_mutex_lock(&lock); snprintf(server.status.message, sizeof(server.status.message), "%s", text); server.status.bad = bad; pthread_mutex_unlock(&lock); }

/* The drive can't be used: said on the TV, and to the page whatever it asks next. */
static void stuck(const char *text) { pthread_mutex_lock(&lock); snprintf(server.stuck, sizeof(server.stuck), "%s", text); server.last = 0; pthread_mutex_unlock(&lock); tell(1, text); }

void koc_import_poll(KocImport *out)
{
    pthread_mutex_lock(&lock);
    server.status.active = server.last && now_ms() - server.last < GONE_MS;
    *out = server.status;
    pthread_mutex_unlock(&lock);
}

static void address(void)
{
    /* A connected datagram socket has the address the PS5 uses towards the network. Nothing is sent. */
    struct sockaddr_in to, mine; socklen_t length = sizeof(mine); char host[16] = "";
    int s = ps5log_ps5_socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return;
    memset(&to, 0, sizeof(to)); memset(&mine, 0, sizeof(mine));
    to.sin_len = sizeof(to); to.sin_family = AF_INET; to.sin_port = htons(53); to.sin_addr.s_addr = htonl(0xc0000201);
    if (!ps5log_ps5_connect(s, (const struct sockaddr *)&to, sizeof(to)) && sceNetGetsockname(s, (struct sockaddr *)&mine, &length) >= 0 && mine.sin_addr.s_addr) {
        uint32_t a = ntohl(mine.sin_addr.s_addr); snprintf(host, sizeof(host), "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
    }
    ps5log_ps5_close(s);
    pthread_mutex_lock(&lock); memcpy(server.status.host, host, sizeof(host)); pthread_mutex_unlock(&lock);
}

static int nearby(uint32_t network)
{
    uint32_t a = ntohl(network);
    return a >> 24 == 127 || a >> 24 == 10 || a >> 20 == 0xac1 || a >> 16 == 0xc0a8 || a >> 16 == 0xa9fe;
}

/* Waits in short steps, so the screen can end it at any time. 0, or -1. */
static int ready(int s, short what, int timeout)
{
    for (int waited = 0; !server.stop && waited < timeout; waited += 200) {
        struct pollfd one = { s, what, 0 };
        int status = ps5log_ps5_poll(&one, 1, 200);
        if (status > 0) return 0;
        if (status < 0) return -1;
    }
    return -1;
}

static long take(int s, void *data, size_t size, int timeout) { return ready(s, POLLIN, timeout) ? -1 : sceNetRecv(s, data, size, 0); }

static int give(int s, const char *data, size_t size)
{
    while (size) {
        long sent = ready(s, POLLOUT, 5000) ? -1 : ps5log_ps5_send(s, data, size > 16384 ? 16384 : size, 0);
        if (sent <= 0) return -1;
        data += sent; size -= (size_t)sent;
    }
    return 0;
}

static void reply(int s, const char *status, const char *type, const char *body)
{
    char head[420];
    snprintf(head, sizeof(head), "HTTP/1.1 %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n"
             "Referrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n\r\n", status, type, strlen(body));
    if (!give(s, head, strlen(head))) (void)give(s, body, strlen(body));
}

static int say(int s, const char *status, const char *message)       /* message: our own words, nothing to escape */
{
    char body[200]; snprintf(body, sizeof(body), "{\"message\":\"%s\"}", message); reply(s, status, "application/json", body); return -1;
}

/* free: 0 when it can't be told. The screen moves on only after the page has its answer. */
static int stands(int s, uint64_t have, int done)
{
    int complete = done && koc_game_ready(server.folder);
    uint64_t room = koc_game_room(&server.drive);
    char body[200];
    snprintf(body, sizeof(body), "{\"have\":%llu,\"done\":%s,\"complete\":%s,\"free\":%llu,\"place\":\"%s\"}", (unsigned long long)have, done ? "true" : "false",
             complete ? "true" : "false", (unsigned long long)(room == UINT64_MAX ? 0 : room), server.drive.name);
    reply(s, "200 OK", "application/json", body);
    if (complete) { pthread_mutex_lock(&lock); server.status.complete = 1; pthread_mutex_unlock(&lock); }
    return 0;
}

/* NAME=VALUE of the query, as it stands: none of the page's values needs escaping. */
static int value(const char *query, const char *name, char *out, size_t size)
{
    size_t length = strlen(name);
    for (const char *at = query; at && *at; at = strchr(at, '&') ? strchr(at, '&') + 1 : NULL)
        if (!strncmp(at, name, length) && at[length] == '=') {
            size_t n = strcspn(at + length + 1, "&");
            if (n >= size) return 0;
            memcpy(out, at + length + 1, n); out[n] = 0; return 1;
        }
    return 0;
}

static int amount(const char *text, uint64_t *out)
{
    uint64_t v = 0; size_t n = 0;
    for (; text[n] >= '0' && text[n] <= '9'; n++) { if (n == 14) return 0; v = v * 10 + (uint64_t)(text[n] - '0'); }
    *out = v; return n && !text[n];
}

static int quantity(const char *query, const char *name, uint64_t *out) { char text[24]; return value(query, name, text, sizeof(text)) && amount(text, out); }

/* How large the file on its way is, kept beside it: a piece of another version of the game is no use. */
static uint64_t begun(const char *note, uint64_t size, int set)
{
    char text[24] = ""; uint64_t was = 0; ssize_t got; int file;
    if (set) {
        int n = snprintf(text, sizeof(text), "%llu", (unsigned long long)size);
        if ((file = open(note, O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0) return 0;
        got = write(file, text, (size_t)n); (void)fsync(file); (void)close(file);
        return got == n ? size : 0;
    }
    if ((file = open(note, O_RDONLY)) < 0) return 0;
    got = read(file, text, sizeof(text) - 1); (void)close(file);
    return got > 0 && amount(text, &was) ? was : 0;
}

typedef struct { char method[8], path[24], query[200]; uint64_t body; size_t early; int expect; } Request;

/* GET /, and with the code GET /file (how much is here) and PUT /file (the next piece). */
static int file(int s, const Request *r, uint8_t *block)
{
    static const char cant[] = "The PS5 can't write to this drive. Go back on the TV and pick another one.", full_up[] = "This drive is full. Make room, or go back on the TV and pick another one.",
                      failed[] = "Writing to this drive failed. Go back on the TV and pick another one.";
    char name[32], part[KOC_FOLDER + 80], note[KOC_FOLDER + 80], whole[KOC_FOLDER + 40], full[160];
    uint64_t size, from, have = 0, before = 0, all = 0, one = 0, of = 0, done = 0;
    struct stat info;
    size_t held = r->early;
    int out, broken = 0;

    if (!value(r->query, "name", name, sizeof(name)) || koc_game_name(name) < 0 || !quantity(r->query, "size", &size) || size < 4097 || size > 60000000000ull)
        return say(s, "400 Bad Request", "That isn't one of the game's files.");
    if (server.stuck[0]) return say(s, "507 Insufficient Storage", server.stuck);
    if (koc_game_folder(&server.drive, server.folder, 1)) { stuck(cant); return say(s, "507 Insufficient Storage", cant); }
    snprintf(whole, sizeof(whole), "%s/%s", server.folder, name); snprintf(part, sizeof(part), "%s.part", whole); snprintf(note, sizeof(note), "%s.size", whole);
    if (!stat(whole, &info) && (uint64_t)info.st_size == size && koc_game_whole(whole, name)) return stands(s, size, 1);
    if (!stat(part, &info) && begun(note, size, 0) == size && (uint64_t)info.st_size <= size) have = (uint64_t)info.st_size;
    /* After a power cut, the last piece may have its length but not its bytes: it comes again. */
    if (have && !server.seen[koc_game_name(name)]) { uint64_t sure = have > PIECE_MAX ? have - PIECE_MAX : 0; have = truncate(part, (off_t)sure) ? 0 : sure; }
    server.seen[koc_game_name(name)] = 1;
    if (!strcmp(r->method, "GET")) return stands(s, have, 0);
    if (!quantity(r->query, "from", &from) || !r->body || r->body > PIECE_MAX || from + r->body > size) return say(s, "400 Bad Request", "That piece doesn't fit the file.");
    if (from != have) { snprintf(full, sizeof(full), "{\"have\":%llu,\"message\":\"Going on from another place.\"}", (unsigned long long)have); reply(s, "409 Conflict", "application/json", full); return -1; }
    (void)quantity(r->query, "before", &before); (void)quantity(r->query, "all", &all); (void)quantity(r->query, "n", &one); (void)quantity(r->query, "of", &of);
    if (all < before + size) all = before + size;
    if (!have) (void)unlink(part);
    if ((!have && !begun(note, size, 1)) || (out = open(part, O_WRONLY | O_CREAT, 0666)) < 0) { stuck(errno == ENOSPC ? full_up : cant); return say(s, "507 Insufficient Storage", server.stuck); }
    pthread_mutex_lock(&lock);
    if (!server.last || now_ms() - server.last > GONE_MS) { server.since = now_ms(); server.counted = 0; server.status.rate = 0; }
    server.last = now_ms(); server.status.bad = 0; server.status.message[0] = 0; server.status.total = all; server.status.received = before + have;
    server.status.part = one < 100 ? (int)one : 0; server.status.parts = of < 100 ? (int)of : 0; memcpy(server.status.file, name, sizeof(name));
    pthread_mutex_unlock(&lock);
    if (r->expect) (void)give(s, "HTTP/1.1 100 Continue\r\n\r\n", 25);

    while (done < r->body) {
        uint64_t left = r->body - done, now;
        while (held < BLOCK && held < left) {
            long got = take(s, block + held, (left < BLOCK ? (size_t)left : BLOCK) - held, STALL_MS);
            if (got <= 0) { broken = 1; break; }
            held += (size_t)got;
        }
        for (size_t written = 0; written < held;) {
            ssize_t wrote = pwrite(out, block + written, held - written, (off_t)(from + done + written));
            if (wrote <= 0) { broken = errno == ENOSPC || !wrote ? 3 : 2; break; }
            written += (size_t)wrote;
        }
        if (broken > 1) break;
        done += held; now = now_ms();
        pthread_mutex_lock(&lock);
        server.status.received = before + from + done; server.counted += held; server.last = now;
        if (now - server.since >= 1000) {
            uint64_t rate = server.counted * 1000 / (now - server.since);
            server.status.rate = server.status.rate ? (server.status.rate * 3 + rate) / 4 : rate; server.since = now; server.counted = 0;
        }
        pthread_mutex_unlock(&lock);
        held = 0;
        if (broken) break;
    }
    /* Only what is truly on the drive counts, or a power cut could leave a hole in a file that looks whole. */
    if (fsync(out) && broken < 2) broken = errno == ENOSPC ? 3 : 2;
    if (close(out) && broken < 2) broken = 2;
    if (broken > 1) {
        (void)truncate(part, (off_t)from);
        stuck(broken == 3 ? full_up : failed); return say(s, "507 Insufficient Storage", server.stuck);
    }
    if (broken) return -1;                          /* the page asks again where to go on */
    if (from + done == size) {
        if (!koc_game_whole(part, name)) { (void)unlink(part); tell(1, "A file didn't arrive whole. It is being sent again."); return say(s, "422 Unprocessable Content", "This file isn't whole. In Steam, use Verify integrity of game files, then send it again."); }
        if (rename(part, whole)) { stuck(failed); return say(s, "507 Insufficient Storage", failed); }
        (void)unlink(note);
        return stands(s, size, 1);
    }
    return stands(s, from + done, 0);
}

static int read_head(int s, Request *r, char *text)
{
    size_t used = 0; char *body, *line, *next, *mark, extra; char target[230], version[12];
    do {
        long got = used == HEAD - 1 ? -1 : take(s, text + used, HEAD - 1 - used, 4000);
        if (got <= 0) return -1;
        used += (size_t)got; text[used] = 0;
    } while (!(body = strstr(text, "\r\n\r\n")));
    body += 4;
    if (!(line = strstr(text, "\r\n"))) return -1;
    *line = 0;
    if (sscanf(text, "%7s %229s %11s %c", r->method, target, version, &extra) != 3 || strncmp(version, "HTTP/1.", 7)) return -1;
    if ((mark = strchr(target, '?'))) { *mark++ = 0; if (strlen(mark) >= sizeof(r->query)) return -1; memcpy(r->query, mark, strlen(mark) + 1); }
    if (strlen(target) >= sizeof(r->path)) return -1;
    memcpy(r->path, target, strlen(target) + 1);
    for (line += 2; line < body - 2; line = next + 2) {
        if (!(next = strstr(line, "\r\n"))) return -1;
        *next = 0;
        if (!strncasecmp(line, "transfer-encoding:", 18)) return -1;
        if (!strncasecmp(line, "expect:", 7)) r->expect = 1;
        if (!strncasecmp(line, "content-length:", 15)) { line += 15; while (*line == ' ') line++; if (r->body || !amount(line, &r->body)) return -1; }
    }
    r->early = used - (size_t)(body - text);
    if (r->early > r->body) return -1;
    memmove(text, body, r->early);
    return 0;
}

static void handle(int s, uint8_t *block)
{
    Request r; char key[8]; unsigned differs = 0;

    memset(&r, 0, sizeof(r));
    if (read_head(s, &r, (char *)block)) { (void)say(s, "400 Bad Request", "The PS5 didn't understand that."); return; }
    if (!strcmp(r.method, "GET") && !strcmp(r.path, "/")) { reply(s, "200 OK", "text/html", koc_page); return; }
    if (strcmp(r.path, "/file") || (strcmp(r.method, "GET") && strcmp(r.method, "PUT"))) { (void)say(s, "404 Not Found", "Open the address shown on the TV."); return; }
    memset(key, 0, sizeof(key));
    if (!value(r.query, "key", key, sizeof(key))) key[0] = 0;
    for (int i = 0; i < 6; i++) differs |= (unsigned)(key[i] ^ server.status.key[i]);
    if (differs || key[6]) { usleep(300000); (void)say(s, "403 Forbidden", "That isn't the code on the TV."); return; }
    (void)file(s, &r, block);
}

/* Browsers open connections ahead of time that say nothing for a while. Only one that speaks is dealt with. */
static void *serve(void *unused)
{
    uint8_t *block = mmap(NULL, BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    struct pollfd all[1 + WAITING]; uint64_t came[1 + WAITING], again = 0; int count = 1;
    (void)unused;
    all[0].fd = server.listener;
    while (block != MAP_FAILED && !server.stop) {
        if (now_ms() >= again) { address(); again = now_ms() + 3000; }
        /* The console's poll takes one socket at a time. */
        int any = 0;
        for (int i = 0; i < count; i++) { all[i].events = POLLIN; all[i].revents = 0; if (ps5log_ps5_poll(&all[i], 1, 0) > 0) any = 1; else all[i].revents = 0; }
        if (!any) usleep(20000);
        for (int i = count - 1; i > 0; i--) {
            if (!all[i].revents && now_ms() - came[i] < QUIET_MS) continue;
            if (all[i].revents & POLLIN) {
                handle(all[i].fd, block);
                /* Closing with unread bytes resets the connection, and the browser would lose the answer. */
                if (!ps5log_ps5_shutdown(all[i].fd, SHUT_WR)) for (uint64_t end = now_ms() + 1500; now_ms() < end && take(all[i].fd, block, BLOCK, 400) > 0;) {}
            }
            ps5log_ps5_close(all[i].fd); count--; all[i] = all[count]; came[i] = came[count];
        }
        if (all[0].revents & POLLIN) {
            struct sockaddr_in peer; socklen_t length = sizeof(peer); int big = 1 << 20, s;
            memset(&peer, 0, sizeof(peer));
            if ((s = sceNetAccept(server.listener, (struct sockaddr *)&peer, &length)) < 0) { usleep(50000); continue; }
            if (!nearby(peer.sin_addr.s_addr)) { ps5log_ps5_close(s); continue; }
            (void)ps5log_ps5_setsockopt(s, SOL_SOCKET, SO_RCVBUF, &big, sizeof(big));
            if (count == 1 + WAITING) { ps5log_ps5_close(all[1].fd); count--; memmove(all + 1, all + 2, (size_t)(count - 1) * sizeof(all[0])); memmove(came + 1, came + 2, (size_t)(count - 1) * sizeof(came[0])); }
            all[count].fd = s; came[count++] = now_ms();
        }
    }
    if (block != MAP_FAILED) munmap(block, BLOCK); else tell(1, "Not enough memory. Close the app and open it again.");
    for (int i = 0; i < count; i++) ps5log_ps5_close(all[i].fd);
    return NULL;
}

static void make_key(char key[8])
{
    uint32_t dice; int random = open("/dev/urandom", O_RDONLY), got = random < 0 ? 0 : (int)read(random, &dice, sizeof(dice));
    if (random >= 0) close(random);
    /* Only a code for one screen on one home network, so the clock will do where the system's dice are out of reach. */
    if (got != sizeof(dice)) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); dice = ((uint32_t)t.tv_nsec * 2654435761u) ^ ((uint32_t)t.tv_sec * 40503u) ^ (uint32_t)((uintptr_t)&t >> 4); dice ^= dice >> 15; }
    snprintf(key, 8, "%06u", dice % 1000000u);
}

int koc_import_start(const KocDrive *drive)
{
    static char key[8];
    if (!key[0]) make_key(key);
    memset(&server, 0, sizeof(server)); server.status.failed = 1; server.drive = *drive;
    memcpy(server.status.key, key, sizeof(key));
    (void)sceNetInit();
    for (unsigned port = 8080; port < 8090; port++) {
        struct sockaddr_in at; int on = 1, s = ps5log_ps5_socket(AF_INET, SOCK_STREAM, 0);
        if (s < 0) break;
        memset(&at, 0, sizeof(at)); at.sin_len = sizeof(at); at.sin_family = AF_INET; at.sin_port = htons((uint16_t)port);
        (void)ps5log_ps5_setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
        if (sceNetBind(s, (const struct sockaddr *)&at, sizeof(at)) < 0 || sceNetListen(s, 8) < 0) { ps5log_ps5_close(s); continue; }
        server.listener = s; server.status.port = port; server.status.failed = 0; address();
        pthread_attr_t attributes; int status;
        pthread_attr_init(&attributes); pthread_attr_setstacksize(&attributes, 256 << 10);     /* the console's own size is small */
        status = pthread_create(&server.thread, &attributes, serve, NULL);
        pthread_attr_destroy(&attributes);
        if (status) { ps5log_ps5_close(s); break; }
        server.started = 1; return 0;
    }
    server.status.failed = 1; tell(1, "The import couldn't start. Check the PS5's network, then close the app and open it again.");
    return -1;
}

void koc_import_stop(void)
{
    if (!server.started) return;
    server.stop = 1; pthread_join(server.thread, NULL); server.started = 0;
}
