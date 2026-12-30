#include "koc_steam.h"
#include "koc_api.h"
#include "koc_net.h"
#include "koc_unpack.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Knockout City: Private Server Edition, as it is on Steam. The game is finished, so its last build is the one. */
enum { APP = 2915930, DEPOT = 2915931, WORKERS = 8, HOSTS = 20, CHUNKS = 65536, BIG = 16 << 20, KEEP = 64 };
#define MANIFEST 2008125273549109062ull
#define API "api.steampowered.com"
/* Steam's message numbers and results. */
enum { MULTI = 1, SERVICE_ANSWER = 147, SERVICE_CALL = 151, LOG_OFF = 706, LOGON_ANSWER = 751, LOGGED_OFF = 757, KEY_CALL = 5438, KEY_ANSWER = 5439,
       LOGON = 5514, FREE_CALL = 5572, FREE_ANSWER = 5573, HELLO = 9805, PROTOCOL = 65580, OK = 1, NO_CONNECTION = 3, ACCESS_DENIED = 15,
       UNAVAILABLE = 20, TRY_ANOTHER = 48, RATE_LIMIT = 84 };

typedef struct { uint8_t sha[20]; uint32_t size, packed; uint64_t at; } Chunk;

/* What Steam said about the game. Kept while the app runs, so going on after a stop needs no new sign-in. */
static struct {
    int ready, hosts; char host[HOSTS][72];
    KocKey key; Chunk *chunks;
    struct { int first, count; uint64_t size; } file[KOC_FILES];
    uint32_t most, most_packed;
} plan;

static struct {
    pthread_t thread; int started; atomic_int stop, ended;
    KocDrive drive; char folder[KOC_FOLDER];
    KocSteam status;
    uint64_t since, counted;
} job;

/* The file that is being loaded; its workers share it under the lock. */
static struct {
    int file, next, prefix, count; atomic_int working;
    uint64_t base, bytes, last;         /* of all files before; of this one; when a piece last came */
    char fatal[120];
    uint8_t done[CHUNKS];
} run;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }
static int stopped(void) { return atomic_load(&job.stop); }
/* 1 when it was cut short. */
static int rest(int ms) { for (; ms > 0 && !stopped(); ms -= 50) usleep(50000); return stopped(); }

/* Never a name, a code, a link, a login or a key. */
__attribute__((format(printf, 1, 2))) static void say(const char *format, ...)
{
    char line[200]; va_list list;
    va_start(list, format); vsnprintf(line, sizeof(line), format, list); va_end(list);
    koc_net_say(line);
}

static void phase(KocSteamPhase to, const char *message)
{
    pthread_mutex_lock(&lock);
    job.status.phase = to; snprintf(job.status.message, sizeof(job.status.message), "%s", message);
    if (to != KOC_STEAM_SCAN) memset(job.status.link, 0, sizeof(job.status.link));
    pthread_mutex_unlock(&lock);
}

static int fail(const char *message) { if (!stopped()) { say("steam failed: %s", message); phase(KOC_STEAM_FAILED, message); } return -1; }

/* ---- small things ---------------------------------------------------------------------------------- */

static void dice(uint8_t *out, size_t size)
{
    static uint32_t count;
    int from = open("/dev/urandom", O_RDONLY); ssize_t got = from < 0 ? 0 : read(from, out, size);
    if (from >= 0) close(from);
    if (got == (ssize_t)size) return;
    for (size_t at = 0; at < size; at += 20) {
        struct { struct timespec real, run; const void *where; uint32_t count; } seed; uint8_t sum[20];
        memset(&seed, 0, sizeof(seed));
        clock_gettime(CLOCK_REALTIME, &seed.real); clock_gettime(CLOCK_MONOTONIC, &seed.run); seed.where = &seed; seed.count = ++count;
        koc_sha1(&seed, sizeof(seed), sum); memcpy(out + at, sum, size - at < 20 ? size - at : 20);
    }
}

static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/* out: room for size * 4 / 3 + 5. */
static void to_base64(const uint8_t *in, size_t size, char *out)
{
    for (size_t i = 0; i < size; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < size ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < size ? in[i + 2] : 0);
        *out++ = alphabet[v >> 18]; *out++ = alphabet[v >> 12 & 63];
        *out++ = i + 1 < size ? alphabet[v >> 6 & 63] : '='; *out++ = i + 2 < size ? alphabet[v & 63] : '=';
    }
    *out = 0;
}

static long from_base64(const uint8_t *in, size_t size, uint8_t *out, size_t capacity)
{
    uint32_t bits = 0; int have = 0; size_t made = 0;
    for (size_t i = 0; i < size && in[i] != '='; i++) {
        const char *at = in[i] ? strchr(alphabet, in[i]) : NULL;
        if (in[i] == '\n' || in[i] == '\r' || in[i] == ' ') continue;
        if (!at) return -1;
        bits = bits << 6 | (uint32_t)(at - alphabet); have += 6;
        if (have >= 8) { have -= 8; if (made == capacity) return -1; out[made++] = (uint8_t)(bits >> have); }
    }
    return (long)made;
}

static uint32_t le32(const uint8_t *at) { return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24; }
static void put32(uint8_t *at, uint32_t v) { for (int i = 0; i < 4; i++) at[i] = (uint8_t)(v >> (8 * i)); }

/* ---- Steam's messages: protocol buffers --------------------------------------------------------------- */

typedef struct { uint8_t data[6144]; size_t size; int full; } Body;

static void add(Body *b, const void *data, size_t size)
{
    if (size > sizeof(b->data) - b->size) { b->full = 1; return; }
    memcpy(b->data + b->size, data, size); b->size += size;
}
static void add_varint(Body *b, uint64_t v) { uint8_t c; do { c = (uint8_t)((v & 127) | (v > 127 ? 128 : 0)); add(b, &c, 1); } while (v >>= 7); }
static void add_number(Body *b, unsigned field, uint64_t v) { add_varint(b, field << 3); add_varint(b, v); }
static void add_fixed(Body *b, unsigned field, uint64_t v, int bytes)
{
    uint8_t out[8]; for (int i = 0; i < bytes; i++) out[i] = (uint8_t)(v >> (8 * i));
    add_varint(b, field << 3 | (bytes == 8 ? 1u : 5u)); add(b, out, (size_t)bytes);
}
static void add_bytes(Body *b, unsigned field, const void *data, size_t size) { add_varint(b, field << 3 | 2u); add_varint(b, size); add(b, data, size); }
static void add_text(Body *b, unsigned field, const char *text) { add_bytes(b, field, text, strlen(text)); }

typedef struct { unsigned number; int wire; uint64_t value; const uint8_t *data; size_t size; } Field;

static int varint(const uint8_t **at, const uint8_t *end, uint64_t *out)
{
    uint64_t v = 0;
    for (int shift = 0; shift < 64 && *at < end; shift += 7) { uint8_t c = *(*at)++; v |= (uint64_t)(c & 127) << shift; if (c < 128) { *out = v; return 1; } }
    return 0;
}

/* The next field: 1, or 0 at the end and where it can't be read. */
static int next(const uint8_t **at, const uint8_t *end, Field *f)
{
    uint64_t v;
    memset(f, 0, sizeof(*f));
    if (*at >= end || !varint(at, end, &v)) return 0;
    f->number = (unsigned)(v >> 3); f->wire = (int)(v & 7);
    if (f->wire == 0) return varint(at, end, &f->value);
    if (f->wire == 2) { if (!varint(at, end, &v) || v > (uint64_t)(end - *at)) return 0; f->data = *at; f->size = (size_t)v; *at += v; return 1; }
    if (f->wire == 1 || f->wire == 5) {
        int bytes = f->wire == 1 ? 8 : 4;
        if (end - *at < bytes) return 0;
        for (int i = bytes; i--;) f->value = f->value << 8 | (*at)[i];
        *at += bytes; return 1;
    }
    return 0;
}

static int text_of(const Field *f, char *out, size_t size)
{
    if (f->wire != 2 || f->size >= size) return 0;
    memcpy(out, f->data, f->size); out[f->size] = 0; return 1;
}

/* ---- HTTP over a connection that stays open ------------------------------------------------------------- */

typedef struct { KocLink link; int open, port, result; char host[72]; size_t at, have; uint8_t raw[32768]; } Http;

static void http_close(Http *h) { if (h->open) koc_link_close(&h->link); h->open = 0; h->at = h->have = 0; }

/* Exactly size bytes, first those that are here already. */
static int take(Http *h, uint8_t *out, size_t size)
{
    while (size) {
        size_t here = h->have - h->at;
        long got;
        if (here) { got = (long)(here < size ? here : size); memcpy(out, h->raw + h->at, (size_t)got); h->at += (size_t)got; }
        else {
            int direct = size >= 4096;
            h->at = h->have = 0;
            got = koc_link_read(&h->link, direct ? out : h->raw, direct ? size : sizeof(h->raw));
            if (got <= 0) return got ? (int)got : KOC_NET_CONNECT;
            if (!direct) { h->have = (size_t)got; continue; }
        }
        out += got; size -= (size_t)got;
    }
    return 0;
}

/* One line of the head; the rest of a very long one is left out. */
static int line(Http *h, char *out, size_t size)
{
    size_t used = 0; uint8_t c; int status;
    for (;;) {
        if ((status = take(h, &c, 1))) return status;
        if (c == '\n') break;
        if (c != '\r' && used + 1 < size) out[used++] = (char)c;
    }
    out[used] = 0;
    return 0;
}

static int http_once(Http *h, const char *host, int port, const char *request, size_t length, uint8_t *out, size_t capacity, size_t *size)
{
    char text[512]; int status, code = 0, chunked = 0, last = 0; uint64_t whole = UINT64_MAX;

    *size = 0; h->result = 0;
    if (!h->open || h->port != port || strcmp(h->host, host)) {
        http_close(h);
        if ((status = koc_link_open(&h->link, host, port, &job.stop))) return status;
        snprintf(h->host, sizeof(h->host), "%s", host); h->port = port; h->open = 1;
    }
    if ((status = koc_link_write(&h->link, request, length)) || (status = line(h, text, sizeof(text)))) goto broken;
    status = KOC_NET_ANSWER;
    if (sscanf(text, "HTTP/1.%*1[01] %3d", &code) != 1 || code < 100 || code > 599) goto broken;
    for (;;) {
        if ((status = line(h, text, sizeof(text)))) goto broken;
        if (!text[0]) break;
        if (!strncasecmp(text, "content-length:", 15)) whole = strtoull(text + 15, NULL, 10);
        else if (!strncasecmp(text, "transfer-encoding:", 18)) chunked = strstr(text, "chunked") != NULL;
        else if (!strncasecmp(text, "connection:", 11)) last = strstr(text, "close") || strstr(text, "Close");
        else if (!strncasecmp(text, "x-eresult:", 10)) h->result = atoi(text + 10);
    }
    if (code == 101) return code;
    if (code == 204 || code == 304) whole = 0;
    if (chunked) for (;;) {
        char *end; unsigned long n;
        if ((status = line(h, text, sizeof(text)))) goto broken;
        n = strtoul(text, &end, 16); status = KOC_NET_ANSWER;
        if (end == text || n > capacity - *size) goto broken;
        if (!n) { do if ((status = line(h, text, sizeof(text)))) goto broken; while (text[0]); break; }
        if ((status = take(h, out + *size, n)) || (status = line(h, text, sizeof(text)))) goto broken;
        *size += n;
    } else if (whole != UINT64_MAX) {
        status = KOC_NET_ANSWER; if (whole > capacity) goto broken;
        if ((status = take(h, out, (size_t)whole))) goto broken;
        *size = (size_t)whole;
    } else {
        /* It ends when the server hangs up. */
        size_t here = h->have - h->at; long got;
        status = KOC_NET_ANSWER; if (here > capacity) goto broken;
        memcpy(out, h->raw + h->at, here); *size = here;
        do {
            if (*size == capacity) goto broken;
            if ((got = koc_link_read(&h->link, out + *size, capacity - *size)) > 0) *size += (size_t)got;
        } while (got > 0);
        if (got < 0) { status = (int)got; goto broken; }
        last = 1;
    }
    if (last) http_close(h);
    return code;
broken:
    http_close(h); *size = 0;
    return status;
}

/* A kept connection may have been closed by the server meanwhile: then once more, on a new one. */
static int http(Http *h, const char *host, int port, const char *request, size_t length, uint8_t *out, size_t capacity, size_t *size)
{
    int kept = h->open && h->port == port && !strcmp(h->host, host), status = http_once(h, host, port, request, length, out, capacity, size);
    return status < 0 && kept && !stopped() ? http_once(h, host, port, request, length, out, capacity, size) : status;
}

static int http_get(Http *h, const char *host, const char *path, uint8_t *out, size_t capacity, size_t *size)
{
    char request[400];
    int n = snprintf(request, sizeof(request), "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: knockout-city-ps5/1.0\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: keep-alive\r\n\r\n", path, host);
    return n < (int)sizeof(request) ? http(h, host, 443, request, (size_t)n, out, capacity, size) : KOC_NET_ANSWER;
}

/* ---- signing in with the phone ----------------------------------------------------------------------------- */

static Http web;                                /* the one the main thread uses */
static uint8_t *big[2];                         /* BIG bytes each, while Steam is asked */
static uint8_t seed[16];                        /* this run's made-up computer */
static char account[128], ticket[4096];         /* only until the sign-in is done */

static void forget(void) { memset(account, 0, sizeof(account)); memset(ticket, 0, sizeof(ticket)); }

/* The form Steam's own programs describe a computer in; here it is random numbers. */
static void add_machine(Body *b, unsigned field)
{
    static const char *const names[] = { "BB3", "FF2", "3B3" };
    uint8_t id[200]; size_t n = 0;
    id[n++] = 0; memcpy(id + n, "MessageObject", 14); n += 14;
    for (int i = 0; i < 3; i++) {
        uint8_t text[20], sum[20];
        memcpy(text, names[i], 4); memcpy(text + 4, seed, 16); koc_sha1(text, 20, sum);
        id[n++] = 1; memcpy(id + n, names[i], 4); n += 4;
        for (int k = 0; k < 20; k++) n += (size_t)snprintf((char *)id + n, 3, "%02x", sum[k]);
        id[n++] = 0;
    }
    id[n++] = 8; id[n++] = 8;
    add_bytes(b, field, id, n);
}

/* One of the sign-in's calls. Steam's result, or KOC_NET_. The answer is in big[0]. */
static int auth(const char *method, const Body *body, size_t *size)
{
    static char request[2400]; static char coded[1200];
    size_t form = 23; int n, status;
    if (body->full || body->size > 800) return KOC_NET_ANSWER;
    to_base64(body->data, body->size, coded);
    for (const char *c = coded; *c; c++) form += *c == '+' || *c == '/' || *c == '=' ? 3 : 1;
    n = snprintf(request, sizeof(request), "POST /IAuthenticationService/%s/v1/ HTTP/1.1\r\nHost: " API "\r\nUser-Agent: knockout-city-ps5/1.0\r\nAccept: */*\r\n"
                 "Accept-Encoding: identity\r\nConnection: keep-alive\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: %zu\r\n\r\ninput_protobuf_encoded=", method, form);
    for (const char *c = coded; *c; c++) {
        if (n + 4 > (int)sizeof(request)) return KOC_NET_ANSWER;
        if (*c == '+' || *c == '/' || *c == '=') n += snprintf(request + n, 4, "%s", *c == '+' ? "%2B" : *c == '/' ? "%2F" : "%3D"); else request[n++] = *c;
    }
    status = http(&web, API, 443, request, (size_t)n, big[0], BIG, size);
    if (status < 0) return status;
    if (status != 200) say("steam %s http=%d result=%d", method, status, web.result);
    return status == 200 && web.result ? web.result : status == 429 ? RATE_LIMIT : status == 200 ? OK : KOC_NET_ANSWER;
}

static int show_link(const Field *f)
{
    char link[96];
    if (!text_of(f, link, sizeof(link)) || strncmp(link, "https://s.team/", 15)) return 0;
    phase(KOC_STEAM_SCAN, "");
    pthread_mutex_lock(&lock); memcpy(job.status.link, link, sizeof(link)); pthread_mutex_unlock(&lock);
    return 1;
}

/* Until somebody says yes on their phone; account and ticket are the sign-in. 0, or -1. */
static int scan(void)
{
    int silent = 0;
    for (int codes = 0; codes < 20 && !stopped(); codes++) {
        static Body body; Body details = { .size = 0 };
        const uint8_t *at; Field f; size_t size; uint8_t request[64]; size_t request_size = 0;
        uint64_t client = 0; float interval = 5; int result, shown = 0;

        add_text(&details, 1, "Knockout City (PS5)"); add_number(&details, 2, 1); add_number(&details, 3, 20); add_machine(&details, 6);
        memset(&body, 0, sizeof(body));
        add_text(&body, 1, "Knockout City (PS5)"); add_number(&body, 2, 1); add_bytes(&body, 3, details.data, details.size); add_text(&body, 4, "Client");
        result = auth("BeginAuthSessionViaQR", &body, &size);
        say("steam code %d result=%d detail=%d", codes + 1, result, koc_net_detail());
        if (result == RATE_LIMIT) return fail("Steam asks to wait a while before trying again. Try again in half an hour.");
        if (result != OK) {
            if (++silent == 4) return fail(result < 0 ? "Steam doesn't answer. Check the PS5's internet connection, then try again." : "Steam didn't start the sign-in. Try again in a few minutes.");
            if (rest(3000)) return -1;
            continue;
        }
        for (at = big[0]; next(&at, big[0] + size, &f);) {
            if (f.number == 1 && f.wire == 0) client = f.value;
            if (f.number == 2) shown = show_link(&f);
            if (f.number == 3 && f.wire == 2 && f.size <= sizeof(request)) { memcpy(request, f.data, f.size); request_size = f.size; }
            if (f.number == 4 && f.wire == 5) { uint32_t bits = (uint32_t)f.value; memcpy(&interval, &bits, 4); }
        }
        if (!client || !shown || !request_size) return fail("Steam's answer wasn't what this app expects.");
        if (!(interval >= 1 && interval <= 30)) interval = 5;
        silent = 0;
        for (int asked = 0; !rest((int)(interval * 1000)); asked++) {
            memset(&body, 0, sizeof(body)); add_number(&body, 1, client); add_bytes(&body, 2, request, request_size);
            result = auth("PollAuthSessionStatus", &body, &size);
            if (result < 0) { if (!(silent++ % 6)) say("steam poll result=%d detail=%d", result, koc_net_detail()); if (silent < 24) continue; }
            if (result != OK) { say("steam code over result=%d after=%d", result, asked + 1); break; }      /* it ran out: a new one */
            silent = 0;
            for (at = big[0]; next(&at, big[0] + size, &f);) {
                if (f.number == 1 && f.wire == 0 && f.value) client = f.value;
                if (f.number == 2 && f.size) (void)show_link(&f);
                if (f.number == 3) (void)text_of(&f, ticket, sizeof(ticket));
                if (f.number == 5 && f.value) { pthread_mutex_lock(&lock); snprintf(job.status.message, sizeof(job.status.message), "Now say yes on your phone."); pthread_mutex_unlock(&lock); }
                if (f.number == 6) (void)text_of(&f, account, sizeof(account));
            }
            memset(big[0], 0, size);
            if (ticket[0] && account[0]) { say("steam sign-in approved after=%d", asked + 1); phase(KOC_STEAM_SIGNING_IN, ""); return 0; }
        }
        silent = 0;
    }
    return fail("The code wasn't scanned. Go back and pick Steam again for a new one.");
}

/* ---- the connection the Steam program itself uses: messages over a WebSocket --------------------------------- */

typedef struct { uint32_t kind; uint64_t job, steamid; uint64_t session; int result; const uint8_t *body; size_t size; } Message;

static struct { uint64_t steamid, session, job; const uint8_t *more; size_t left; } cm;

static int frame_out(int kind, const uint8_t *data, size_t size)
{
    static uint8_t frame[14 + 8192];
    uint8_t mask[4]; size_t n = 2;
    if (size > 8192) return KOC_NET_ANSWER;
    frame[0] = (uint8_t)(128 | kind);
    if (size < 126) frame[1] = (uint8_t)(128 | size);
    else { frame[1] = 128 | 126; frame[2] = (uint8_t)(size >> 8); frame[3] = (uint8_t)size; n = 4; }
    dice(mask, 4); memcpy(frame + n, mask, 4); n += 4;
    for (size_t i = 0; i < size; i++) frame[n + i] = data[i] ^ mask[i & 3];
    kind = koc_link_write(&web.link, frame, n + size);
    memset(frame, 0, n + size);
    return kind;
}

/* One whole message into big[0]. */
static int frames_in(size_t *size)
{
    size_t used = 0;
    for (;;) {
        uint8_t head[2], more[8]; uint64_t n; int status, kind;
        if ((status = take(&web, head, 2))) return status;
        kind = head[0] & 15; n = head[1] & 127;
        if (head[1] & 128) return KOC_NET_ANSWER;
        if (n >= 126) { int bytes = n == 126 ? 2 : 8; if ((status = take(&web, more, (size_t)bytes))) return status; n = 0; for (int i = 0; i < bytes; i++) n = n << 8 | more[i]; }
        if (kind >= 8) {
            uint8_t small[125];
            if (n > sizeof(small)) return KOC_NET_ANSWER;
            if ((status = take(&web, small, (size_t)n))) return status;
            if (kind == 8) return KOC_NET_CONNECT;
            if (kind == 9) (void)frame_out(10, small, (size_t)n);
            continue;
        }
        if (n > BIG - used) return KOC_NET_ANSWER;
        if ((status = take(&web, big[0] + used, (size_t)n))) return status;
        used += (size_t)n;
        if (head[0] & 128) { *size = used; return 0; }
    }
}

static int send_message(uint32_t kind, const char *service, const Body *body, uint64_t number)
{
    static uint8_t packet[8192]; Body head = { .size = 0 }; size_t n; int status;
    if (cm.steamid) { add_fixed(&head, 1, cm.steamid, 8); add_number(&head, 2, cm.session); }
    if (number) add_fixed(&head, 10, number, 8);
    if (service) add_text(&head, 12, service);
    n = 8 + head.size + body->size;
    if (head.full || body->full || n > sizeof(packet)) return KOC_NET_ANSWER;
    put32(packet, kind | 0x80000000u); put32(packet + 4, (uint32_t)head.size);
    memcpy(packet + 8, head.data, head.size); memcpy(packet + 8 + head.size, body->data, body->size);
    status = frame_out(2, packet, n);
    memset(packet, 0, n);
    return status;
}

/* The next message; its body lasts until the one after it is asked for. */
static int next_message(Message *m)
{
    for (;;) {
        const uint8_t *at, *part, *end; size_t size; uint32_t head; int status, inner = cm.left >= 4; Field f;
        if (inner) {
            size = le32(cm.more);
            if (size > cm.left - 4) { cm.left = 0; continue; }
            at = cm.more + 4; cm.more += 4 + size; cm.left -= 4 + size;
        } else { cm.left = 0; if ((status = frames_in(&size))) return status; at = big[0]; }
        if (size < 8 || !(le32(at) & 0x80000000u) || (head = le32(at + 4)) > size - 8) continue;
        memset(m, 0, sizeof(*m)); m->kind = le32(at) & 0x7fffffffu;
        for (part = at + 8, end = part + head; next(&part, end, &f);) {
            if (f.number == 1) m->steamid = f.value;
            if (f.number == 2) m->session = f.value;
            if (f.number == 11) m->job = f.value;
            if (f.number == 13) m->result = (int)f.value;
        }
        m->body = at + 8 + head; m->size = size - 8 - head;
        if (m->kind != MULTI) return 0;
        if (inner) continue;
        /* Several messages in one, usually compressed. */
        { uint64_t whole = 0; const uint8_t *data = NULL; size_t length = 0;
          for (part = m->body, end = part + m->size; next(&part, end, &f);) { if (f.number == 1) whole = f.value; if (f.number == 2 && f.wire == 2) { data = f.data; length = f.size; } }
          if (whole) { long made = data ? koc_gunzip(data, length, big[1], BIG) : -1; if (made < 0) { say("steam packed message size=%zu can't be read", length); continue; } data = big[1]; length = (size_t)made; }
          cm.more = data; cm.left = data ? length : 0; }
    }
}

static int wait_message(uint32_t kind, uint64_t number, Message *m)
{
    uint64_t until = now_ms() + 20000;
    while (now_ms() < until && !stopped()) {
        int status = next_message(m);
        if (status) return status;
        if (m->kind == LOGGED_OFF) { say("steam signed us off"); return KOC_NET_CONNECT; }
        if (m->kind == kind && (!number || m->job == number)) return 0;
    }
    return KOC_NET_TIMEOUT;
}

static int call(uint32_t kind, uint32_t answer, const char *service, const Body *body, Message *m)
{
    uint64_t number = ++cm.job;
    int status = send_message(kind, service, body, number);
    return status ? status : wait_message(answer, number, m);
}

/* To one of Steam's servers for its programs. */
static int connect_cm(const char *endpoint)
{
    char host[72], request[420], *colon; uint8_t random[16]; char key[32]; size_t size; int port, n, status; Body hello = { .size = 0 };
    snprintf(host, sizeof(host), "%s", endpoint);
    if (!(colon = strrchr(host, ':'))) return KOC_NET_ANSWER;
    *colon = 0; port = atoi(colon + 1);
    if (port < 1 || port > 65535) return KOC_NET_ANSWER;
    dice(random, sizeof(random)); to_base64(random, sizeof(random), key);
    n = snprintf(request, sizeof(request), "GET /cmsocket/ HTTP/1.1\r\nHost: %s\r\nUser-Agent: knockout-city-ps5/1.0\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n", port == 443 ? host : endpoint, key);
    memset(&cm, 0, sizeof(cm));
    status = http_once(&web, host, port, request, (size_t)n, big[0], BIG, &size);
    if (status != 101) { http_close(&web); return status < 0 ? status : KOC_NET_ANSWER; }
    add_number(&hello, 1, PROTOCOL);
    return send_message(HELLO, NULL, &hello, 0);
}

/* Steam's result for the sign-in, or KOC_NET_. */
static int logon(unsigned *cell)
{
    static Body body; Body address = { .size = 0 }; Message m; int status, result = 0; const uint8_t *at; Field f; uint32_t made_up;
    memset(&body, 0, sizeof(body)); memcpy(&made_up, seed, 4);
    add_fixed(&address, 1, made_up | 1u, 4);
    add_number(&body, 1, PROTOCOL); add_number(&body, 3, 0); add_number(&body, 5, 1771); add_text(&body, 6, "english"); add_number(&body, 7, 20); add_number(&body, 8, 1);
    add_bytes(&body, 11, address.data, address.size); add_machine(&body, 30); add_text(&body, 50, account); add_text(&body, 96, "Knockout City (PS5)");
    add_number(&body, 102, 1); add_text(&body, 108, ticket);
    cm.steamid = 0x0110000100000000ull; cm.session = 0;
    status = send_message(LOGON, NULL, &body, 0);
    memset(&body, 0, sizeof(body));
    if (status || (status = wait_message(LOGON_ANSWER, 0, &m))) return status;
    for (at = m.body; next(&at, m.body + m.size, &f);) { if (f.number == 1) result = (int)f.value; if (f.number == 7 && f.wire == 0) *cell = (unsigned)f.value; }
    cm.steamid = m.steamid; cm.session = m.session;
    return result;
}

/* Signed in: the game added to the account if it isn't there, its key, and leave to load its list of files. */
static int ask(uint64_t *code)
{
    Message m; Field f; const uint8_t *at; int status, result = 0, tries;
    Body body = { .size = 0 };

    add_number(&body, 2, APP);
    status = call(FREE_CALL, FREE_ANSWER, NULL, &body, &m);
    if (!status) for (at = m.body; next(&at, m.body + m.size, &f);) if (f.number == 1) result = (int)f.value;
    say("steam free licence status=%d result=%d", status, result);
    if (status && status != KOC_NET_TIMEOUT) return status;     /* without an answer, the key tells */
    for (tries = 0; tries < 4; tries++) {
        int have = 0;
        result = 0; memset(&body, 0, sizeof(body)); add_number(&body, 1, DEPOT); add_number(&body, 2, APP);
        if ((status = call(KEY_CALL, KEY_ANSWER, NULL, &body, &m))) return status;
        for (at = m.body; next(&at, m.body + m.size, &f);) {
            if (f.number == 1) result = (int)f.value;
            if (f.number == 3 && f.wire == 2 && f.size == 32) { koc_key(&plan.key, f.data); have = 1; }
        }
        say("steam depot key result=%d have=%d", result, have);
        if (result == OK && have) break;
        if (rest(2000)) return KOC_NET_TIMEOUT;     /* a licence that was just added takes a moment */
    }
    if (tries == 4) return result ? result : ACCESS_DENIED;
    memset(&body, 0, sizeof(body)); add_number(&body, 1, APP); add_number(&body, 2, DEPOT); add_number(&body, 3, MANIFEST); add_text(&body, 4, "public");
    if ((status = call(SERVICE_CALL, SERVICE_ANSWER, "ContentServerDirectory.GetManifestRequestCode#1", &body, &m))) return status;
    for (at = m.body; next(&at, m.body + m.size, &f);) if (f.number == 1 && f.wire != 2) *code = f.value;
    say("steam list code result=%d have=%d", m.result, *code != 0);
    if (!*code) return m.result > OK ? m.result : ACCESS_DENIED;
    return OK;
}

/* The sign-in isn't needed any more: take it back, so it doesn't stay in the account's list of devices. After a stop
 * it is still sent, only the answer isn't waited for. */
static void take_back(void)
{
    Message m; Body body = { .size = 0 }; int status;
    add_text(&body, 1, ticket); add_number(&body, 2, 1);
    memset(&m, 0, sizeof(m));
    status = call(SERVICE_CALL, SERVICE_ANSWER, "Authentication.RevokeToken#1", &body, &m);
    say("steam sign-in taken back status=%d result=%d", status, status ? 0 : m.result);
    memset(&body, 0, sizeof(body)); if (!status) (void)send_message(LOG_OFF, NULL, &body, 0);
}

/* ---- the list of the game's files ------------------------------------------------------------------------------ */

static int plain_host(const char *host)
{
    for (const char *c = host; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '-')) return 0;
    return host[0] != 0;
}

/* The servers the files come from, the nearest first. */
static int find_hosts(unsigned cell)
{
    char path[120]; size_t size; int status;
    snprintf(path, sizeof(path), "/IContentServerDirectoryService/GetServersForSteamPipe/v1/?cell_id=%u&max_servers=%d", cell, HOSTS);
    status = http_get(&web, API, path, big[0], BIG - 1, &size);
    if (status == 200) {
        big[0][size] = 0; plan.hosts = 0;
        for (const char *one = koc_json_first(koc_json_member(koc_json_member((const char *)big[0], "response"), "servers")); one && plan.hosts < HOSTS; one = koc_json_next(one)) {
            char kind[24] = "", secure[24] = "", host[72] = "", name[72] = "";
            (void)koc_json_text(koc_json_member(one, "type"), kind, sizeof(kind)); (void)koc_json_text(koc_json_member(one, "https_support"), secure, sizeof(secure));
            (void)koc_json_text(koc_json_member(one, "host"), host, sizeof(host));
            if (!koc_json_text(koc_json_member(one, "vhost"), name, sizeof(name))) memcpy(name, host, sizeof(name));
            if ((strcmp(kind, "SteamCache") && strcmp(kind, "CDN")) || (strcmp(secure, "mandatory") && strcmp(secure, "optional")) || koc_json_member(one, "allowed_app_ids") ||
                strcmp(host, name) || !plain_host(host)) continue;
            memcpy(plan.host[plan.hosts++], host, sizeof(host));
        }
    }
    say("steam servers http=%d count=%d detail=%d", status, plan.hosts, koc_net_detail());
    return plan.hosts;
}

/* Which of the game's files a path in the list is. The server that comes with the game isn't needed. */
static int wanted(const char *path)
{
    const char *name = path;
    for (const char *c = path; *c; c++) if (*c == '\\' || *c == '/') name = c + 1;
    return strstr(path, "Server") ? -1 : koc_game_name(name);
}

static int which(const Field *f)
{
    static uint8_t coded[1024]; char name[256]; long n; int file;
    if (!text_of(f, name, sizeof(name))) name[0] = 0;
    if (name[0] && (file = wanted(name)) >= 0) return file;
    if ((n = from_base64(f->data, f->size, coded, sizeof(coded) - 1)) < 0 || (n = koc_decrypt(&plan.key, coded, (size_t)n)) < 0) return -1;
    coded[16 + n] = 0;
    return wanted((const char *)coded + 16);
}

static int read_file(const uint8_t *at, const uint8_t *end, int *used)
{
    Field f, g; const uint8_t *from = at, *c; int file = -1, first = *used, n = 0; uint64_t size = 0, sum = 0;
    while (next(&at, end, &f)) { if (f.number == 1 && f.wire == 2) file = which(&f); if (f.number == 2 && f.wire == 0) size = f.value; }
    if (file < 0 || plan.file[file].count) return 0;
    for (at = from; next(&at, end, &f);) {
        Chunk chunk;
        if (f.number != 6 || f.wire != 2) continue;
        memset(&chunk, 0, sizeof(chunk));
        for (c = f.data; next(&c, f.data + f.size, &g);) {
            if (g.number == 1 && g.wire == 2 && g.size == 20) memcpy(chunk.sha, g.data, 20);
            if (g.number == 3) chunk.at = g.value;
            if (g.number == 4) chunk.size = (uint32_t)g.value;
            if (g.number == 5) chunk.packed = (uint32_t)g.value;
        }
        if (first + n == CHUNKS || !chunk.size || chunk.size > 8u << 20 || !chunk.packed || chunk.packed > 9u << 20) return -1;
        plan.chunks[first + n++] = chunk;
        if (chunk.size > plan.most) plan.most = chunk.size;
        if (chunk.packed > plan.most_packed) plan.most_packed = chunk.packed;
    }
    /* In the order they have in the file. */
    for (int gap = n / 2; gap; gap /= 2) for (int i = gap; i < n; i++) {
        Chunk one = plan.chunks[first + i]; int k = i;
        for (; k >= gap && plan.chunks[first + k - gap].at > one.at; k -= gap) plan.chunks[first + k] = plan.chunks[first + k - gap];
        plan.chunks[first + k] = one;
    }
    for (int i = 0; i < n; i++) { if (plan.chunks[first + i].at != sum) return -1; sum += plan.chunks[first + i].size; }
    if (!n || sum != size) return -1;
    plan.file[file].first = first; plan.file[file].count = n; plan.file[file].size = size; *used += n;
    return 0;
}

static int read_list(uint64_t code)
{
    char path[120]; size_t size = 0; long made = -1; int status = 0, used = 0;
    snprintf(path, sizeof(path), "/depot/%d/manifest/%llu/5/%llu", DEPOT, MANIFEST, (unsigned long long)code);
    for (int i = 0; i < 10 && !stopped(); i++) {
        status = http_get(&web, plan.host[i % plan.hosts], path, big[0], BIG, &size);
        if (status == 200 && (made = koc_unzip(big[0], size, big[1], BIG)) > 0) break;
        say("steam list http=%d detail=%d size=%zu", status, koc_net_detail(), size); made = -1;
        if (rest(500)) return -1;
    }
    if (made < 0) return fail(stopped() ? "" : "Steam didn't hand out the list of the game's files. Try again in a few minutes.");
    for (const uint8_t *at = big[1], *end = at + made; end - at >= 8;) {
        uint32_t kind = le32(at), length = le32(at + 4); const uint8_t *part = at + 8, *stop; Field f;
        if (length > (size_t)(end - part)) break;
        at = stop = part + length;
        if (kind != 0x71f617d0u) continue;
        while (next(&part, stop, &f)) if (f.number == 1 && f.wire == 2 && read_file(f.data, f.data + f.size, &used)) return fail("Steam's list of the game's files can't be read.");
    }
    say("steam list bytes=%ld pieces=%d sizes=%llu,%llu,%llu largest=%u,%u", made, used, (unsigned long long)plan.file[0].size, (unsigned long long)plan.file[1].size,
        (unsigned long long)plan.file[2].size, plan.most, plan.most_packed);
    for (int i = 0; i < KOC_FILES; i++) if (!plan.file[i].count) return fail("Steam's list doesn't have all of the game's files.");
    return 0;
}

/* From nothing to the list of pieces to load. */
static int prepare(void)
{
    static char servers[10][72]; size_t size; int count = 0, status = 0, result = 0; unsigned cell = 0; uint64_t code = 0;

    memset(&plan.file, 0, sizeof(plan.file)); plan.most = plan.most_packed = 0;
    dice(seed, sizeof(seed));
    for (int i = 0; i < 4 && status != 200; i++) {
        if (i && rest(2000)) return -1;
        status = http_get(&web, API, "/ISteamDirectory/GetCMListForConnect/v1/?cellid=0&cmtype=websockets&maxcount=20", big[0], BIG - 1, &size);
    }
    if (status == 200) {
        big[0][size] = 0;
        for (const char *one = koc_json_first(koc_json_member(koc_json_member((const char *)big[0], "response"), "serverlist")); one && count < 10; one = koc_json_next(one))
            if (koc_json_text(koc_json_member(one, "endpoint"), servers[count], sizeof(servers[0])) && strchr(servers[count], ':')) count++;
    }
    say("steam directory http=%d servers=%d detail=%d", status, count, koc_net_detail());
    if (!count) return fail("Steam doesn't answer. Check the PS5's internet connection, then try again.");
    if (scan()) return -1;

    for (int i = 0; i < count && !stopped(); i++) {
        if ((status = connect_cm(servers[i]))) { say("steam server %d status=%d detail=%d", i + 1, status, koc_net_detail()); http_close(&web); continue; }
        result = logon(&cell);
        say("steam sign-in server=%d result=%d", i + 1, result);
        if (result == OK) {
            phase(KOC_STEAM_PREPARING, ""); result = ask(&code);
            if (result != OK) say("steam asking result=%d", result);
            if (code || stopped() || i + 1 == count || (result > 0 && result != NO_CONNECTION && result != UNAVAILABLE && result != TRY_ANOTHER)) take_back();
        }
        http_close(&web);
        if (code) break;
        if (result > 0 && result != NO_CONNECTION && result != UNAVAILABLE && result != TRY_ANOTHER) break;
    }
    forget();
    if (stopped()) return -1;
    if (!code) return fail(result == RATE_LIMIT ? "Steam asks to wait a while before trying again. Try again in half an hour." :
                           result == ACCESS_DENIED ? "Steam didn't give this account the game. Add \"Knockout City - Private Server Edition\" to your library, then try again." :
                           result > 0 ? "Steam refused the sign-in. Go back and try again." : "The connection to Steam was lost. Go back and try again.");
    if (!find_hosts(cell) && !find_hosts(0)) return fail("Steam's download servers can't be found. Try again in a few minutes.");
    return read_list(code);
}

/* ---- loading ------------------------------------------------------------------------------------------------------ */

static void fatal(const char *message) { pthread_mutex_lock(&lock); if (!run.fatal[0]) snprintf(run.fatal, sizeof(run.fatal), "%s", message); pthread_mutex_unlock(&lock); }

/* One piece, whole and right, at *out. 0, 1 when it isn't, the server's HTTP status, or KOC_NET_. */
static int fetch(Http *h, const char *host, const Chunk *chunk, uint8_t *in, uint8_t *out, uint8_t *room)
{
    char path[100]; size_t size; uint8_t sum[20]; long plain; int status, n = snprintf(path, sizeof(path), "/depot/%d/chunk/", DEPOT);
    for (int i = 0; i < 20; i++) n += snprintf(path + n, 3, "%02x", chunk->sha[i]);
    if ((status = http_get(h, host, path, in, plan.most_packed + 64, &size)) != 200) return status;
    if ((plain = koc_decrypt(&plan.key, in, size)) < 0 || koc_unpack(in + 16, (size_t)plain, out, chunk->size, room, koc_unpack_room())) return 1;
    koc_sha1(out, chunk->size, sum);
    return memcmp(sum, chunk->sha, 20) != 0;
}

typedef struct { int number, file; } Lane;

static void *work(void *opaque)
{
    const Lane lane = *(const Lane *)opaque;
    const size_t room_at = sizeof(Http) + plan.most_packed + 64 + plan.most + 64, room_start = (room_at + 63) & ~(size_t)63, all = room_start + koc_unpack_room();
    uint8_t *memory = mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    Http *h = (Http *)(void *)memory; uint8_t *in, *out;
    int host = lane.number % plan.hosts, first = plan.file[run.file].first;

    if (memory == MAP_FAILED) { if (!lane.number) fatal("Not enough memory. Close the app and open it again."); atomic_fetch_sub(&run.working, 1); return NULL; }
    in = memory + sizeof(Http); out = in + plan.most_packed + 64;
    for (;;) {
        const Chunk *chunk; int mine, misses = 0, refused = 0, wrong = 0, status; size_t done = 0;
        pthread_mutex_lock(&lock); mine = run.fatal[0] || run.next >= run.count ? -1 : run.next++; pthread_mutex_unlock(&lock);
        if (mine < 0 || stopped()) break;
        chunk = &plan.chunks[first + mine];
        while ((status = fetch(h, plan.host[host], chunk, in, out, memory + room_start))) {
            if (stopped() || run.fatal[0]) goto end;
            if (misses < 2 || !(misses % 10)) say("steam piece %d server=%d status=%d detail=%d try=%d", mine, host, status, koc_net_detail(), misses + 1);
            refused += status >= 400 && status < 500 && status != 429; wrong += status == 1;
            if (refused > 2 * plan.hosts + 4) { fatal("Steam's servers don't hand out the game now. Try again later: it goes on from here."); goto end; }
            if (wrong > 12) { fatal("A part of the game keeps arriving damaged. Try again later: it goes on from here."); goto end; }
            http_close(h); host = (host + 1) % plan.hosts;
            if (rest(misses < 5 ? 250 << misses : 8000)) goto end;
            misses++;
        }
        while (done < chunk->size) {
            ssize_t wrote = pwrite(lane.file, out + done, chunk->size - done, (off_t)(chunk->at + done));
            if (wrote <= 0) {
                say("steam write errno=%d", wrote ? errno : 0);
                fatal(!wrote || errno == ENOSPC ? "This drive is full. Make room, or go back and pick another one." : "Writing to this drive failed. Go back and pick another one.");
                goto end;
            }
            done += (size_t)wrote;
        }
        pthread_mutex_lock(&lock);
        run.done[mine] = 1; run.bytes += chunk->size; run.last = now_ms(); job.counted += chunk->size;
        while (run.prefix < run.count && run.done[run.prefix]) run.prefix++;
        pthread_mutex_unlock(&lock);
    }
end:
    http_close(h);
    munmap(memory, all);
    atomic_fetch_sub(&run.working, 1);
    return NULL;
}

/* The note beside a file on its way: its size, and while pieces come in out of order, how much of it is safely
 * there from its start. The import takes only the short form, and starts over where it finds the long one. */
static int note(const char *path, uint64_t size, uint64_t safe, int open_end)
{
    char text[64]; int file, n = snprintf(text, sizeof(text), "%llu", (unsigned long long)size), ok;
    if (open_end) n += snprintf(text + n, sizeof(text) - (size_t)n, " %014llu", (unsigned long long)safe);
    if ((file = open(path, O_WRONLY | O_CREAT, 0666)) < 0) return -1;
    ok = pwrite(file, text, (size_t)n, 0) == n && !ftruncate(file, n) && !fsync(file);
    return close(file) || !ok ? -1 : 0;
}

/* How much of the file is there and right, from its start. */
static uint64_t begun(const char *part, const char *path, uint64_t size)
{
    char text[64] = "", *end; struct stat info; uint64_t safe; int file = open(path, O_RDONLY); ssize_t got;
    if (file < 0) return 0;
    got = read(file, text, sizeof(text) - 1); (void)close(file);
    if (got <= 0 || stat(part, &info) || strtoull(text, &end, 10) != size) return 0;
    if (*end == ' ') { safe = strtoull(end, NULL, 10); return safe < (uint64_t)info.st_size ? safe : (uint64_t)info.st_size; }
    /* The import's: after a power cut its last piece may have its length but not its bytes. */
    return info.st_size > 64 << 20 ? (uint64_t)info.st_size - (64 << 20) : 0;
}

/* How it goes, for the screen. */
static void tell(uint64_t now)
{
    pthread_mutex_lock(&lock);
    job.status.received = run.base + run.bytes;
    if (now - job.since >= 1000) {
        uint64_t rate = job.counted * 1000 / (now - job.since);
        job.status.rate = job.status.rate ? (job.status.rate * 3 + rate) / 4 : rate; job.since = now; job.counted = 0;
    }
    if (now > run.last && now - run.last > 12000) { job.status.rate = 0; snprintf(job.status.message, sizeof(job.status.message), "Steam doesn't answer. Trying again\xe2\x80\xa6"); }
    else job.status.message[0] = 0;
    pthread_mutex_unlock(&lock);
}

/* One file: 0 when it is there, or -1. */
static int load(int i)
{
    static Lane lanes[WORKERS]; pthread_t threads[WORKERS]; pthread_attr_t attributes;
    char whole[KOC_FOLDER + 40], part[KOC_FOLDER + 80], notes[KOC_FOLDER + 80];
    const uint64_t size = plan.file[i].size; const Chunk *chunks = plan.chunks + plan.file[i].first;
    struct stat info; uint64_t have, end, again = 0; int file, first = 0, saved, started = 0, ok, bad = 0;

    snprintf(whole, sizeof(whole), "%s/%s", job.folder, koc_game_files[i]); snprintf(part, sizeof(part), "%s.part", whole); snprintf(notes, sizeof(notes), "%s.size", whole);
    pthread_mutex_lock(&lock);
    job.status.part = i + 1; snprintf(job.status.file, sizeof(job.status.file), "%s", koc_game_files[i]);
    pthread_mutex_unlock(&lock);
    if (!stat(whole, &info) && (uint64_t)info.st_size == size && koc_game_whole(whole, koc_game_files[i])) { run.base += size; run.bytes = 0; return 0; }

    have = begun(part, notes, size);
    while (first < plan.file[i].count && chunks[first].at + chunks[first].size <= have) first++;
    have = first < plan.file[i].count ? chunks[first].at : size;
    if (note(notes, size, have, 1) || (file = open(part, O_RDWR | O_CREAT, 0666)) < 0) { say("steam file errno=%d", errno); return fail(errno == ENOSPC ? "This drive is full. Make room, or go back and pick another one." : "The PS5 can't write to this drive. Go back and pick another one."); }
    if (ftruncate(file, (off_t)have)) say("steam cut errno=%d", errno);
    say("steam file %d pieces=%d from=%d", i + 1, plan.file[i].count, first);
    pthread_mutex_lock(&lock);
    run.file = i; run.next = run.prefix = first; run.count = plan.file[i].count; run.bytes = have; run.fatal[0] = 0; run.last = now_ms();
    memset(run.done, 0, sizeof(run.done)); memset(run.done, 1, (size_t)first);
    job.since = now_ms(); job.counted = 0;
    pthread_mutex_unlock(&lock);
    saved = first;

    pthread_attr_init(&attributes); pthread_attr_setstacksize(&attributes, 512 << 10);
    if (first < run.count) for (int n = 0; n < WORKERS; n++) {
        lanes[n] = (Lane){ n, file };
        atomic_fetch_add(&run.working, 1);
        if (pthread_create(&threads[started], &attributes, work, &lanes[n])) { atomic_fetch_sub(&run.working, 1); break; }
        started++;
    }
    pthread_attr_destroy(&attributes);
    if (!started && first < run.count) fatal("Not enough memory. Close the app and open it again.");
    while (atomic_load(&run.working)) {
        uint64_t now = now_ms(); int prefix;
        usleep(100000);
        if (now < again) continue;
        again = now + 400; tell(now);
        pthread_mutex_lock(&lock); prefix = run.prefix; pthread_mutex_unlock(&lock);
        /* Only what is truly on the drive counts when it goes on from here another time. */
        if (prefix - saved >= KEEP && prefix < run.count && !fsync(file) && !note(notes, size, chunks[prefix].at, 1)) saved = prefix;
    }
    for (int n = 0; n < started; n++) pthread_join(threads[n], NULL);
    ok = run.prefix == run.count; end = ok ? size : chunks[run.prefix].at;
    if (ftruncate(file, (off_t)end) || fsync(file)) bad = 1;
    if (close(file)) bad = 1;
    say("steam file %d done=%d of=%d bad=%d errno=%d", i + 1, run.prefix, run.count, bad, bad ? errno : 0);
    if (!bad) (void)note(notes, size, 0, 0);
    if (run.fatal[0]) return fail(run.fatal);
    if (bad) return fail("Writing to this drive failed. Go back and pick another one.");
    if (!ok) return fail("The download stopped. Go back and try again: it goes on from here.");
    if (!koc_game_whole(part, koc_game_files[i])) { (void)unlink(part); (void)unlink(notes); return fail("A file of the game didn't come out right. Go back and try again."); }
    if (rename(part, whole)) return fail("Writing to this drive failed. Go back and pick another one.");
    (void)unlink(notes);
    run.base += size; run.bytes = 0;
    return 0;
}

static void go_on(void)
{
    int check;
    uint64_t began = now_ms();
    if (koc_net_ready()) { (void)fail("The PS5 couldn't make a secure connection. Close the app and open it again."); return; }
    if ((check = koc_unpack_check())) { say("steam self-check=%d", check); (void)fail("This app isn't working right. Get it again."); return; }
    if (!plan.ready) {
        if (!plan.chunks) { void *room = mmap(NULL, sizeof(Chunk) * CHUNKS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); plan.chunks = room == MAP_FAILED ? NULL : room; }
        big[0] = mmap(NULL, 2 * BIG, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (!plan.chunks || big[0] == MAP_FAILED) { (void)fail("Not enough memory. Close the app and open it again."); return; }
        big[1] = big[0] + BIG;
        plan.ready = !prepare();
        forget(); http_close(&web); memset(&web, 0, sizeof(web));
        munmap(big[0], 2 * BIG);
        if (!plan.ready) return;
    }
    if (koc_game_folder(&job.drive, job.folder, 1)) { (void)fail("The PS5 can't write to this drive. Go back and pick another one."); return; }
    phase(KOC_STEAM_LOADING, "");
    pthread_mutex_lock(&lock);
    job.status.parts = KOC_FILES; job.status.total = plan.file[0].size + plan.file[1].size + plan.file[2].size;
    run.base = run.bytes = 0;
    pthread_mutex_unlock(&lock);
    for (int i = 0; i < KOC_FILES; i++) if (stopped() || load(i)) { say("steam ended after=%us stopped=%d", (unsigned)((now_ms() - began) / 1000), stopped()); return; }
    say("steam done after=%us", (unsigned)((now_ms() - began) / 1000));
    phase(koc_game_ready(job.folder) ? KOC_STEAM_DONE : KOC_STEAM_FAILED, "The game's files didn't come out right. Go back and try again.");
}

static void *serve(void *unused) { (void)unused; go_on(); atomic_store(&job.ended, 1); return NULL; }

int koc_steam_busy(void) { return job.started && !atomic_load(&job.ended); }

int koc_steam_start(const KocDrive *drive)
{
    pthread_attr_t attributes; int status;
    if (koc_steam_busy()) return 1;
    if (job.started) { pthread_join(job.thread, NULL); job.started = 0; }
    memset(&job.status, 0, sizeof(job.status)); job.drive = *drive;
    atomic_store(&job.stop, 0); atomic_store(&job.ended, 0);
    pthread_attr_init(&attributes); pthread_attr_setstacksize(&attributes, 1 << 20);
    status = pthread_create(&job.thread, &attributes, serve, NULL);
    pthread_attr_destroy(&attributes);
    if (status) (void)fail("Not enough memory. Close the app and open it again."); else job.started = 1;
    return 0;
}

void koc_steam_poll(KocSteam *out) { pthread_mutex_lock(&lock); *out = job.status; pthread_mutex_unlock(&lock); }
void koc_steam_stop(void) { atomic_store(&job.stop, 1); }
