/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Anonymous reports to the maintainer's log server; what is sent and why: docs/TELEMETRY.md.
 *
 * Every minute, while "Send anonymous logs" is on: a random install ID (made on this console,
 * tied to nothing else), a random ID for this run, the port version, whether the game is loading
 * or being played (with the FPS and render size), and the lines added to this run's log since
 * the last report. While playing, a small screenshot (at most 480 x 360) every few minutes,
 * taken silently from a frame already on its way to the screen, and live pictures while the
 * maintainer watches this run. The console's model and system software version are sent (the same on
 * every console of that kind), nothing that names one console, its account or its network; the server
 * keeps no IP addresses.
 *
 * Plain HTTP: the title cannot link the PS5's TLS library. The server name is resolved with a
 * small DNS query of our own (the title's libc has no resolver). For testing, the file
 * <data_dir>/telemetry-server.txt can name another server as host[:port]. */
#include "ps5kit/telemetry.h"
#include "ps5kit/jpeg_encode.h"


#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* The port's identity and hooks (ps5kit_telemetry_configure). */
static Ps5kitTelemetryConfig cfg;
#define PROJECT_NAME (cfg.project ? cfg.project : "unnamed-port")
#define PORT_VERSION (cfg.version ? cfg.version : "dev")
Ps5kitThumbnail ps5kit_thumbnail;

/* 1.2.6: what the console is, for the dashboard (nothing that identifies one console): the system
 * software version, the SoC's part number (a PS5 Pro has another chip) and the GPU's name. */
#if defined(__PROSPERO__)
struct telemetry_sw_version { size_t size; char text[0x1c]; uint32_t version; };
extern int32_t sceKernelGetSystemSwVersion(struct telemetry_sw_version *version);
extern int sysctlbyname(const char *, void *, size_t *, const void *, size_t);
#endif
static char gpu_name[64];
static uint32_t gpu_vendor, gpu_device; /* kept for logs; the driver answers 0 for the device */
static char firmware[32], hardware[128];

void ps5kit_telemetry_set_gpu(const char *name, uint32_t vendor_id, uint32_t device_id)
{
    snprintf(gpu_name, sizeof gpu_name, "%s", name ? name : "");
    gpu_vendor = vendor_id;
    gpu_device = device_id;
}

/* Called once on the reporting thread. Keeps only printable ASCII. */
static void describe_console(void)
{
    char soc[64] = "?";
#if defined(__PROSPERO__)
    struct telemetry_sw_version sw = { .size = sizeof sw };
    if (sceKernelGetSystemSwVersion(&sw) == 0) {
        sw.text[sizeof sw.text - 1] = '\0';
        snprintf(firmware, sizeof firmware, "%s", sw.text);
        if (!firmware[0] && sw.version)
            snprintf(firmware, sizeof firmware, "%x.%02x", sw.version >> 24, (sw.version >> 16) & 0xff);
    }
    /* hw.model is the AMD part number of the SoC ("100-000000575" on a PS5, 2026-12-04); a PS5 Pro has
     * another chip. sceKernelGetCpuFrequency answers 0 and the driver's device ID is 0, and
     * sceKernelIsKratos / IsNeoMode / HasNeoMode end the process (tried 2026-12-04): not used. */
    size_t size = sizeof soc - 1;
    if (sysctlbyname("hw.model", soc, &size, NULL, 0) == 0) {
        soc[size < sizeof soc ? size : sizeof soc - 1] = '\0';
        for (size_t end = strlen(soc); end && soc[end - 1] == ' '; --end)
            soc[end - 1] = '\0';
    } else {
        snprintf(soc, sizeof soc, "?");
    }
#endif
    snprintf(hardware, sizeof hardware, "soc %s, gpu %s", soc, gpu_name[0] ? gpu_name : "?");
    for (char *p = firmware; *p; ++p)
        if (*p < 0x20 || *p > 0x7e || *p == '"' || *p == '\\')
            *p = '?';
    for (char *p = hardware; *p; ++p)
        if (*p < 0x20 || *p > 0x7e || *p == '"' || *p == '\\')
            *p = '?';
}
#define DEFAULT_HOST "logs.callmebrado.xyz"
#define DEFAULT_PORT 80
/* <data_dir>/telemetry-server.txt and <data_dir>/install-id.txt */
static char server_file[200], install_file[200];

enum {
    BEAT_SECONDS = 60,
    SHOT_FIRST_SECONDS = 60,   /* after the reporting thread starts (30 s of frames) */
    SHOT_EVERY_SECONDS = 300,
    LOG_CHUNK = 48 * 1024,     /* log bytes per report */
    LOG_SESSION_CAP = 4 << 20, /* log bytes per run */
    FINAL_TAIL = 24 * 1024,
};

volatile uint64_t ps5kit_telemetry_frames;
volatile double ps5kit_telemetry_fps;
volatile double ps5kit_telemetry_fg_fps; /* 1.3.4: frames shown with frame generation, 0 while it is off */

static char log_path[256];
static char host[128] = DEFAULT_HOST;
static unsigned short port = DEFAULT_PORT;
static char install_id[33], session_id[33];
static volatile uint32_t server_ip;       /* network order; 0 = not resolved */
static volatile int reporting;            /* the last settings read said on */
static volatile off_t log_sent;           /* log bytes reported so far */
static const char *volatile stop_reason;
/* How often to report and to send a screenshot (0: never); the server's answers set them. */
static volatile unsigned report_every = BEAT_SECONDS, shot_every = SHOT_EVERY_SECONDS;
static void note_live(const char *answer);
static time_t started;

/* The PS5's own sleep: the title's libc sleep() ended the process on the console. */
int sceKernelUsleep(unsigned int microseconds);
static void wait_ms(unsigned ms)
{
    sceKernelUsleep(ms * 1000u);
}

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* --- small helpers ------------------------------------------------------------------------ */

static void random_hex(char out[33])
{
    unsigned char bytes[16] = {0};
    int fd = open("/dev/urandom", O_RDONLY);
    ssize_t got = fd >= 0 ? read(fd, bytes, sizeof bytes) : -1;
    if (fd >= 0)
        close(fd);
    if (got != (ssize_t)sizeof bytes) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint64_t x = (uint64_t)now.tv_nsec * 0x9e3779b97f4a7c15ull ^ (uint64_t)time(NULL) ^ (uintptr_t)&got;
        for (size_t i = 0; i < sizeof bytes; ++i) {
            x ^= x << 13, x ^= x >> 7, x ^= x << 17;
            bytes[i] ^= (unsigned char)x;
        }
    }
    for (size_t i = 0; i < sizeof bytes; ++i)
        snprintf(out + i * 2, 3, "%02x", bytes[i]);
}

static void load_install_id(void)
{
    FILE *file = fopen(install_file, "r");
    if (file) {
        char line[64] = "";
        const bool ok = fgets(line, sizeof line, file) && strspn(line, "0123456789abcdef") == 32;
        fclose(file);
        if (ok) {
            memcpy(install_id, line, 32);
            install_id[32] = '\0';
            return;
        }
    }
    random_hex(install_id);
    mkdir(cfg.data_dir, 0777);
    file = fopen(install_file, "w");
    if (file) {
        fprintf(file, "%s\n", install_id);
        fclose(file);
    }
}

static void load_server(void)
{
    FILE *file = fopen(server_file, "r");
    if (!file)
        return;
    char line[160] = "";
    if (fgets(line, sizeof line, file)) {
        line[strcspn(line, " \r\n")] = '\0';
        char *colon = strchr(line, ':');
        unsigned value = 0;
        if (colon) {
            *colon = '\0';
            value = (unsigned)strtoul(colon + 1, NULL, 10);
        }
        if (line[0] && strlen(line) < sizeof host) {
            snprintf(host, sizeof host, "%s", line);
            if (value && value < 65536)
                port = (unsigned short)value;
        }
    }
    fclose(file);
}

static bool reporting_enabled(void)
{
    /* Pokopia read its settings file here (the file is the truth: the menu saves it). */
    return cfg.enabled ? cfg.enabled() : true;
}

/* --- DNS: one A query over UDP ------------------------------------------------------------ */

static size_t skip_name(const unsigned char *p, size_t at, size_t size)
{
    while (at < size) {
        const unsigned len = p[at];
        if (len == 0)
            return at + 1;
        if ((len & 0xc0) == 0xc0)
            return at + 2;
        at += 1 + len;
    }
    return size + 1;
}

static uint32_t dns_query(uint32_t resolver, const char *name)
{
    unsigned char packet[512];
    size_t n = 0;
    const uint16_t id = (uint16_t)(time(NULL) ^ (uintptr_t)packet);
    const unsigned char header[12] = { (unsigned char)(id >> 8), (unsigned char)id, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0 };
    memcpy(packet, header, sizeof header);
    n = sizeof header;
    for (const char *label = name; *label;) {
        const size_t len = strcspn(label, ".");
        if (!len || len > 63 || n + len + 6 > sizeof packet)
            return 0;
        packet[n++] = (unsigned char)len;
        memcpy(packet + n, label, len);
        n += len;
        label += len + (label[len] == '.');
    }
    const unsigned char tail[5] = {0, 0, 1, 0, 1}; /* end of name, type A, class IN */
    memcpy(packet + n, tail, sizeof tail);
    n += sizeof tail;

    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return 0;
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = resolver };
    uint32_t answer = 0;
    if (sendto(fd, packet, n, 0, (struct sockaddr *)&to, sizeof to) == (ssize_t)n) {
        struct pollfd wait = { .fd = fd, .events = POLLIN };
        if (poll(&wait, 1, 3000) == 1) {
            unsigned char reply[512];
            const ssize_t got = recv(fd, reply, sizeof reply, 0);
            if (got >= 12 && reply[0] == packet[0] && reply[1] == packet[1] && (reply[3] & 0x0f) == 0) {
                const size_t size = (size_t)got;
                const unsigned answers = (unsigned)reply[6] << 8 | reply[7];
                size_t at = skip_name(reply, 12, size) + 4;
                for (unsigned i = 0; i < answers && at + 10 <= size && !answer; ++i) {
                    at = skip_name(reply, at, size);
                    if (at + 10 > size)
                        break;
                    const unsigned type = (unsigned)reply[at] << 8 | reply[at + 1];
                    const unsigned length = (unsigned)reply[at + 8] << 8 | reply[at + 9];
                    at += 10;
                    if (type == 1 && length == 4 && at + 4 <= size)
                        memcpy(&answer, reply + at, 4);
                    at += length;
                }
            }
        }
    }
    close(fd);
    return answer;
}

static bool resolve(void)
{
    struct in_addr direct;
    if (inet_pton(AF_INET, host, &direct) == 1) {
        server_ip = direct.s_addr;
        return true;
    }
    static const char *const resolvers[] = {"1.1.1.1", "8.8.8.8", "9.9.9.9"};
    for (size_t i = 0; i < sizeof resolvers / sizeof resolvers[0]; ++i) {
        struct in_addr resolver;
        if (inet_pton(AF_INET, resolvers[i], &resolver) != 1)
            continue;
        const uint32_t ip = dns_query(resolver.s_addr, host);
        if (ip) {
            server_ip = ip;
            return true;
        }
    }
    return false;
}

/* --- HTTP --------------------------------------------------------------------------------- */

static bool send_all(int fd, const void *data, size_t size, int timeout_ms)
{
    const char *p = data;
    while (size) {
        struct pollfd wait = { .fd = fd, .events = POLLOUT };
        if (poll(&wait, 1, timeout_ms) != 1)
            return false;
        const ssize_t sent = send(fd, p, size, MSG_NOSIGNAL); /* a closed connection is an error, not a signal */
        if (sent <= 0) {
            if (sent < 0 && (errno == EAGAIN || errno == EINTR))
                continue;
            return false;
        }
        p += sent;
        size -= (size_t)sent;
    }
    return true;
}

static int open_server(int timeout_ms)
{
    const uint32_t ip = server_ip;
    if (!ip)
        return -1;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    const int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = ip };
    bool ok = connect(fd, (struct sockaddr *)&to, sizeof to) == 0;
    if (!ok && errno == EINPROGRESS) {
        struct pollfd wait = { .fd = fd, .events = POLLOUT };
        int error = 0;
        socklen_t length = sizeof error;
        ok = poll(&wait, 1, timeout_ms) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && !error;
    }
    if (ok)
        return fd;
    close(fd);
    return -1;
}

/* The size of a whole answer (headers and body) once its headers are in and give a length, else 0. */
static size_t answer_length(const char *answer)
{
    const char *const end = strstr(answer, "\r\n\r\n");
    if (!end)
        return 0;
    for (const char *line = strstr(answer, "\r\n"); line && line < end; line = strstr(line + 2, "\r\n"))
        if (!strncasecmp(line + 2, "Content-Length:", 15)) {
            const long body = strtol(line + 17, NULL, 10);
            return body >= 0 && body < 1 << 24 ? (size_t)(end + 4 - answer) + (size_t)body : 0;
        }
    return 0;
}

/* POST on an open connection and check for a 2xx answer; the start of the answer (headers and body) goes
 * to `answer` when given. With keep, *keep says afterwards whether the connection can take another. No
 * allocation: safe enough for the final report. */
static bool exchange(int fd, const char *target, const char *type, const void *body, size_t size, int timeout_ms,
                     char *answer, size_t answer_size, bool *keep)
{
    char head[512];
    const int head_size = snprintf(head, sizeof head,
                                   "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: %s/%s\r\n"
                                   "Content-Type: %s\r\nContent-Length: %zu\r\nConnection: %s\r\n\r\n",
                                   target, host, PROJECT_NAME, PORT_VERSION, type, size, keep ? "keep-alive" : "close");
    bool ok = head_size > 0 && (size_t)head_size < sizeof head && send_all(fd, head, (size_t)head_size, timeout_ms) &&
         send_all(fd, body, size, timeout_ms);
    bool whole = false;
    if (ok) {
        char small[32];
        char *reply = answer && answer_size > 16 ? answer : small;
        const size_t room = reply == small ? sizeof small : answer_size;
        size_t got = 0;
        while (got < room - 1) {
            struct pollfd wait = { .fd = fd, .events = POLLIN };
            if (poll(&wait, 1, timeout_ms) != 1)
                break;
            const ssize_t n = recv(fd, reply + got, room - 1 - got, 0);
            if (n <= 0)
                break;
            got += (size_t)n;
            reply[got] = '\0';
            const size_t length = answer_length(reply);
            if (length && got >= length) {
                whole = got == length;
                break;
            }
        }
        reply[got] = '\0';
        ok = got >= 12 && !strncmp(reply, "HTTP/1.", 7) && reply[9] == '2';
        whole = whole && reply[7] == '1' && !strstr(reply, "onnection: close");
    }
    if (keep)
        *keep = whole;
    return ok;
}

/* One POST on a connection of its own. */
static bool http_post(const char *target, const char *type, const void *body, size_t size, int timeout_ms,
                      char *answer, size_t answer_size)
{
    const int fd = open_server(timeout_ms);
    if (fd < 0)
        return false;
    const bool ok = exchange(fd, target, type, body, size, timeout_ms, answer, answer_size, NULL);
    close(fd);
    return ok;
}

/* The same, keeping the connection in *fd (-1: none) for the next one: a new connection for each live
 * picture costs a round trip more than 15 a second leaves. */
static bool http_post_kept(int *fd, const char *target, const char *type, const void *body, size_t size,
                           int timeout_ms, char *answer, size_t answer_size)
{
    if (*fd >= 0) { /* readable before we asked anything: the server closed it */
        struct pollfd idle = { .fd = *fd, .events = POLLIN };
        if (poll(&idle, 1, 0) != 0) {
            close(*fd);
            *fd = -1;
        }
    }
    if (*fd < 0 && (*fd = open_server(timeout_ms)) < 0)
        return false;
    bool keep = false;
    const bool ok = exchange(*fd, target, type, body, size, timeout_ms, answer, answer_size, &keep);
    if (!keep) {
        close(*fd);
        *fd = -1;
    }
    return ok;
}

/* --- reports ------------------------------------------------------------------------------ */

/* JSON string body for raw bytes; bytes above 0x7f as \u00XX so the text is always valid. */
static size_t json_escape(char *out, size_t room, const unsigned char *in, size_t size)
{
    static const char hex[] = "0123456789abcdef";
    size_t n = 0;
    for (size_t i = 0; i < size && n + 7 < room; ++i) {
        const unsigned char c = in[i];
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = (char)c;
        } else if (c == '\n') {
            out[n++] = '\\';
            out[n++] = 'n';
        } else if (c < 0x20 || c > 0x7e) {
            memcpy(out + n, "\\u00", 4);
            out[n + 4] = hex[c >> 4];
            out[n + 5] = hex[c & 15];
            n += 6;
        } else {
            out[n++] = (char)c;
        }
    }
    return n;
}

static void describe(char *state, size_t state_size, char *detail, size_t detail_size)
{
    const uint64_t frames = ps5kit_telemetry_frames;
    snprintf(state, state_size, "%s", stop_reason ? "stopped" : frames ? "in game" : "loading");
    if (stop_reason)
        snprintf(detail, detail_size, "%.120s", stop_reason);
    else if (frames && cfg.detail)
        cfg.detail(detail, detail_size);
    else if (frames && ps5kit_telemetry_fg_fps > 0)
        snprintf(detail, detail_size, "%.0f fps, FG %.0f", ps5kit_telemetry_fps, ps5kit_telemetry_fg_fps);
    else if (frames)
        snprintf(detail, detail_size, "%.0f fps", ps5kit_telemetry_fps);
    else
        detail[0] = '\0';
}

/* {"project":..,"log":"<escaped>"}; returns the length. */
static size_t build_report(char *out, size_t room, const char *state, const char *detail,
                           const unsigned char *log, size_t log_size)
{
    char escaped_detail[300];
    const size_t d = json_escape(escaped_detail, sizeof escaped_detail - 1, (const unsigned char *)detail, strlen(detail));
    escaped_detail[d] = '\0';
    int n = snprintf(out, room,
                     "{\"project\":\"%s\",\"install\":\"%s\",\"session\":\"%s\",\"version\":\"%s\","
                     "\"platform\":\"PS5\",\"firmware\":\"%s\",\"hardware\":\"%s\","
                     "\"state\":\"%s\",\"detail\":\"%s\",\"uptime\":%ld,\"log\":\"",
                     PROJECT_NAME, install_id, session_id, PORT_VERSION, firmware, hardware, state, escaped_detail,
                     (long)(time(NULL) - started));
    if (n < 0 || (size_t)n >= room)
        return 0;
    size_t size = (size_t)n + json_escape(out + n, room - (size_t)n - 3, log, log_size);
    memcpy(out + size, "\"}", 2);
    return size + 2;
}

static void report(void)
{
    static unsigned char log[LOG_CHUNK];
    static char json[LOG_CHUNK * 6 + 2048];
    size_t log_size = 0;
    off_t from = log_sent;
    if (from < LOG_SESSION_CAP) {
        const int fd = open(log_path, O_RDONLY);
        if (fd >= 0) {
            const ssize_t got = pread(fd, log, sizeof log, from);
            close(fd);
            if (got > 0)
                log_size = (size_t)got;
        }
    }
    char state[32], detail[160];
    describe(state, sizeof state, detail, sizeof detail);
    const size_t size = build_report(json, sizeof json, state, detail, log, log_size);
    char answer[1024];
    if (size && http_post("/api/v1/ingest", "application/json", json, size, 8000, answer, sizeof answer)) {
        log_sent = from + (off_t)log_size;
        const char *interval = strstr(answer, "\"interval\":");
        const char *shots = strstr(answer, "\"shot_interval\":");
        if (interval) {
            const long value = strtol(interval + 11, NULL, 10);
            if (value >= 5 && value <= 900)
                report_every = (unsigned)value;
        }
        if (shots) {
            const long value = strtol(shots + 16, NULL, 10);
            if (value == 0 || (value >= 15 && value <= 3600))
                shot_every = (unsigned)value;
        }
        note_live(answer);
    } else {
        server_ip = 0; /* resolve again next time */
    }
}

/* Live view (docs/TELEMETRY.md): only while the maintainer is watching this run on the dashboard, the
 * server's answers carry "live":N, and the game then sends pictures at the rate the maintainer picked (5,
 * 10 or 15 a second, or 1 in the light mode) and its status every few seconds. The first answer without it
 * ends that, as does 20 s without an answer. Between reports a tiny poll every 5 s asks. */
enum { LIVE_HOLD_SECONDS = 20, POLL_SECONDS = 5, LIVE_REPORT_SECONDS = 3, LIVE_MAX_FPS = 15, LIVE_MAX_W = 1280, LIVE_MAX_H = 720 };
static volatile unsigned live_every, live_fps, live_h;
static volatile time_t live_until;
static pthread_mutex_t answer_lock = PTHREAD_MUTEX_INITIALIZER; /* both threads read answers */

static bool live_allowed(void)
{
    return !cfg.live_allowed || cfg.live_allowed();
}

/* Whether live pictures may be taken and sent right now. */
static bool live_now(void)
{
    return reporting && !stop_reason && live_until > time(NULL) && live_allowed();
}

/* A notice in the server's answer ("notice":"text","notice_id":N): shown once per run of the game for
 * each id (ps5kit_notice_text, read by the present loop). Text is kept to printable ASCII. */
char ps5kit_notice_text[128];
volatile unsigned ps5kit_notice_seq;

static void note_notice(const char *answer)
{
    static long shown[8];
    static unsigned shown_count;
    const char *id_at = strstr(answer, "\"notice_id\":");
    const char *text_at = strstr(answer, "\"notice\":");
    if (!id_at || !text_at)
        return;
    const char *start = text_at + 9; /* past "notice": */
    while (*start == ' ')
        ++start;
    if (*start != '"')
        return;
    ++start; /* the text itself */
    const long id = strtol(id_at + 12, NULL, 10);
    if (id <= 0)
        return;
    for (unsigned i = 0; i < shown_count && i < 8; ++i)
        if (shown[i] == id)
            return;
    char text[sizeof ps5kit_notice_text];
    size_t n = 0;
    for (const char *p = start; *p && *p != '"' && n + 1 < sizeof text; ++p) {
        if (*p == '\\' && p[1]) {
            ++p;
            if (*p == 'u') { /* a JSON unicode escape: not drawable here */
                p += (p[1] && p[2] && p[3] && p[4]) ? 4 : 0;
                text[n++] = '?';
                continue;
            }
        }
        text[n++] = (*p >= 32 && *p < 127) ? *p : '?';
    }
    text[n] = '\0';
    if (!n)
        return;
    shown[shown_count++ % 8] = id;
    memcpy(ps5kit_notice_text, text, n + 1);
    __atomic_add_fetch(&ps5kit_notice_seq, 1, __ATOMIC_RELEASE);
}

bool ps5kit_notice_take(char *out, size_t size)
{
    static unsigned taken;
    if (__atomic_load_n(&ps5kit_notice_seq, __ATOMIC_ACQUIRE) == taken)
        return false;
    pthread_mutex_lock(&answer_lock);
    taken = ps5kit_notice_seq;
    snprintf(out, size, "%s", ps5kit_notice_text);
    pthread_mutex_unlock(&answer_lock);
    return true;
}

/* Every accepted report, poll and live picture is answered with these. */
static void note_live(const char *answer)
{
    pthread_mutex_lock(&answer_lock);
    note_notice(answer);
    const char *live = strstr(answer, "\"live\":");
    const long value = live ? strtol(live + 7, NULL, 10) : 0;
    if (value >= 1 && value <= 10) {
        live_every = (unsigned)value;
        const char *fps = strstr(answer, "\"live_fps\":"), *height = strstr(answer, "\"live_h\":");
        const long f = fps ? strtol(fps + 11, NULL, 10) : 0, h = height ? strtol(height + 9, NULL, 10) : 0;
        live_fps = f >= 1 ? (unsigned)(f < LIVE_MAX_FPS ? f : LIVE_MAX_FPS) : 0;
        live_h = h >= 135 && h <= LIVE_MAX_H ? (unsigned)h : 0;
        live_until = time(NULL) + LIVE_HOLD_SECONDS;
    } else {
        live_until = 0;
    }
    pthread_mutex_unlock(&answer_lock);
}

/* --- updates: the newest release and its notes, for Port settings > Updates ----------------------------
 * Asked of the same server (which reads GitHub's releases; the game cannot do TLS). Only the project and
 * this port's version are sent, no IDs, and only while "Send anonymous logs" is on (nothing is sent while
 * it is off, docs/TELEMETRY.md). */
char ps5kit_update_latest[24];
char ps5kit_update_notes[2600];
volatile unsigned ps5kit_update_state;
volatile unsigned ps5kit_update_seq;

/* Copies the JSON string after "key": into out (escapes undone, other text as '?'); false if missing. */
static bool json_string(const char *json, const char *key, char *out, size_t room)
{
    char pattern[32];
    snprintf(pattern, sizeof pattern, "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (!p)
        return false;
    p += strlen(pattern);
    while (*p == ' ')
        ++p;
    if (*p++ != '"')
        return false;
    size_t n = 0;
    for (; *p && *p != '"' && n + 1 < room; ++p) {
        char ch = *p;
        if (ch == '\\' && p[1]) {
            ch = *++p;
            if (ch == 'n')
                ch = '\n';
            else if (ch == 't')
                ch = ' ';
            else if (ch == 'u') {
                p += (p[1] && p[2] && p[3] && p[4]) ? 4 : 0;
                ch = '?';
            }
        }
        out[n++] = (ch == '\n' || (ch >= 32 && ch < 127)) ? ch : '?';
    }
    out[n] = '\0';
    return true;
}

static volatile int update_wanted;
void ps5kit_telemetry_check_update(void)
{
    __atomic_store_n(&update_wanted, 1, __ATOMIC_RELEASE);
}

/* True when the server answered (up to date or not). */
static bool check_update(void)
{
    static char answer[6144];
    char body[128], latest[sizeof ps5kit_update_latest];
    const int n = snprintf(body, sizeof body, "{\"project\":\"%s\",\"version\":\"%s\"}", PROJECT_NAME, PORT_VERSION);
    if (n <= 0 || (size_t)n >= sizeof body ||
        !http_post("/api/v1/release", "application/json", body, (size_t)n, 6000, answer, sizeof answer) ||
        !json_string(answer, "latest", latest, sizeof latest) || !latest[0]) {
        const unsigned was = __atomic_load_n(&ps5kit_update_state, __ATOMIC_ACQUIRE);
        if (was != PS5KIT_UPDATE_CURRENT && was != PS5KIT_UPDATE_AVAILABLE && was != PS5KIT_UPDATE_FAILED) {
            __atomic_store_n(&ps5kit_update_state, PS5KIT_UPDATE_FAILED, __ATOMIC_RELEASE);
            __atomic_add_fetch(&ps5kit_update_seq, 1, __ATOMIC_RELEASE);
        }
        return false;
    }
    const char *flag = strstr(answer, "\"update\":");
    const unsigned state = flag && strtol(flag + 9, NULL, 10) == 1 ? PS5KIT_UPDATE_AVAILABLE : PS5KIT_UPDATE_CURRENT;
    const unsigned old = __atomic_load_n(&ps5kit_update_state, __ATOMIC_ACQUIRE);
    if ((old == PS5KIT_UPDATE_CURRENT || old == PS5KIT_UPDATE_AVAILABLE) && !strcmp(latest, ps5kit_update_latest))
        return true; /* nothing new: leave the text the menu may be drawing alone */
    __atomic_store_n(&ps5kit_update_state, PS5KIT_UPDATE_CHECKING, __ATOMIC_RELEASE);
    snprintf(ps5kit_update_latest, sizeof ps5kit_update_latest, "%s", latest);
    if (!json_string(answer, "notes", ps5kit_update_notes, sizeof ps5kit_update_notes))
        ps5kit_update_notes[0] = '\0';
    __atomic_store_n(&ps5kit_update_state, state, __ATOMIC_RELEASE);
    __atomic_add_fetch(&ps5kit_update_seq, 1, __ATOMIC_RELEASE);
    return true;
}

static void poll_live(void)
{
    char body[160], answer[512];
    const int n = snprintf(body, sizeof body, "{\"project\":\"%s\",\"install\":\"%s\",\"session\":\"%s\"}",
                           PROJECT_NAME, install_id, session_id);
    if (n > 0 && (size_t)n < sizeof body &&
        http_post("/api/v1/poll", "application/json", body, (size_t)n, 4000, answer, sizeof answer))
        note_live(answer);
}

/* Takes the next game frame as a thumbnail (the present thread fills it without stalling the game). */
static bool take_thumbnail_as(bool raw)
{
    Ps5kitThumbnail *thumb = &ps5kit_thumbnail;
    __atomic_store_n(&thumb->ready, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&thumb->want_raw, raw ? 1 : 0, __ATOMIC_RELEASE);
    __atomic_store_n(&thumb->requested, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < 2000 && !__atomic_load_n(&thumb->ready, __ATOMIC_ACQUIRE); ++i)
        wait_ms(5);
    __atomic_store_n(&thumb->requested, 0, __ATOMIC_RELEASE);
    return __atomic_load_n(&thumb->ready, __ATOMIC_ACQUIRE) != 0;
}

static bool take_thumbnail(void)
{
    return take_thumbnail_as(false);
}

#if defined(__PROSPERO__)
extern int compress2(unsigned char *dest, unsigned long *dest_len, const unsigned char *source, unsigned long source_len,
                     int level);
#endif

/* Live pictures: this thread takes and shrinks one while live_sender compresses and sends the other, so
 * the connection's delay does not lower the rate. `full` hands a picture from one to the other. */
typedef struct {
    volatile int full;
    uint32_t width, height;
    unsigned char rgb[LIVE_MAX_W * LIVE_MAX_H * 3];
} LivePicture;
static LivePicture live_pictures[2];

static void *live_sender(void *unused)
{
    (void)unused;
    static unsigned char jpeg[LIVE_MAX_W * LIVE_MAX_H * 3 / 2];
    int fd = -1;
    for (unsigned at = 0;; ) {
        LivePicture *const picture = &live_pictures[at];
        if (!__atomic_load_n(&picture->full, __ATOMIC_ACQUIRE)) {
            const bool live = live_now();
            if (!live && fd >= 0) {
                close(fd);
                fd = -1;
            }
            wait_ms(live ? 2 : 50);
            continue;
        }
        if (live_now()) { /* else the viewer left or reports were switched off meanwhile: dropped */
            const size_t size = ps5kit_jpeg_encode(picture->rgb, picture->width, picture->height, 55, jpeg, sizeof jpeg);
            char target[256], answer[1024];
            snprintf(target, sizeof target,
                     "/api/v1/live?project=%s&install=%s&session=%s&width=%u&height=%u&format=jpeg", PROJECT_NAME,
                     install_id, session_id, picture->width, picture->height);
            if (size && live_now() && http_post_kept(&fd, target, "image/jpeg", jpeg, size, 3000, answer, sizeof answer))
                note_live(answer);
        }
        __atomic_store_n(&picture->full, 0, __ATOMIC_RELEASE);
        at ^= 1u;
    }
    return NULL;
}

/* The copied frame shrunk here (not on the present thread) to at most live_h lines (720 by default), each
 * pixel the average of four samples. False when both pictures are still waiting to be sent. */
static bool take_live_picture(void)
{
    static unsigned at;
    LivePicture *const picture = &live_pictures[at];
    if (__atomic_load_n(&picture->full, __ATOMIC_ACQUIRE))
        return false;
    Ps5kitThumbnail *thumb = &ps5kit_thumbnail;
    const bool ok = take_thumbnail_as(true);
    __atomic_store_n(&thumb->want_raw, 0, __ATOMIC_RELEASE);
    if (!ok || !thumb->raw || !thumb->raw_w || !thumb->raw_h)
        return true;
    const uint32_t source_w = thumb->raw_w, source_h = thumb->raw_h;
    uint32_t height = live_h ? live_h : LIVE_MAX_H;
    if (height > source_h)
        height = source_h;
    uint32_t width = (uint32_t)((uint64_t)height * source_w / source_h) & ~1u;
    if (width > LIVE_MAX_W) {
        width = LIVE_MAX_W;
        height = (uint32_t)((uint64_t)width * source_h / source_w);
    }
    if (!width || !height || height > LIVE_MAX_H)
        return true;
    const unsigned char *frame = thumb->raw;
    const size_t red = thumb->raw_bgra ? 2 : 0, blue = thumb->raw_bgra ? 0 : 2;
    for (uint32_t y = 0; y < height; ++y) {
        const uint32_t y0 = (uint32_t)(((uint64_t)y * 4 + 1) * source_h / (height * 4));
        const uint32_t y1 = (uint32_t)(((uint64_t)y * 4 + 3) * source_h / (height * 4));
        for (uint32_t x = 0; x < width; ++x) {
            const uint32_t x0 = (uint32_t)(((uint64_t)x * 4 + 1) * source_w / (width * 4));
            const uint32_t x1 = (uint32_t)(((uint64_t)x * 4 + 3) * source_w / (width * 4));
            const unsigned char *a = frame + ((size_t)y0 * source_w + x0) * 4, *b = frame + ((size_t)y0 * source_w + x1) * 4;
            const unsigned char *c = frame + ((size_t)y1 * source_w + x0) * 4, *d = frame + ((size_t)y1 * source_w + x1) * 4;
            unsigned char *out = picture->rgb + ((size_t)y * width + x) * 3;
            out[0] = (unsigned char)((a[red] + b[red] + c[red] + d[red] + 2) / 4);
            out[1] = (unsigned char)((a[1] + b[1] + c[1] + d[1] + 2) / 4);
            out[2] = (unsigned char)((a[blue] + b[blue] + c[blue] + d[blue] + 2) / 4);
        }
    }
    __atomic_store_n(&thumb->ready, 0, __ATOMIC_RELEASE);
    picture->width = width;
    picture->height = height;
    __atomic_store_n(&picture->full, 1, __ATOMIC_RELEASE);
    at ^= 1u;
    return true;
}

static void send_screenshot(void)
{
    Ps5kitThumbnail *thumb = &ps5kit_thumbnail;
    if (!take_thumbnail())
        return;
    char target[256];
    snprintf(target, sizeof target,
             "/api/v1/screenshot?project=%s&install=%s&session=%s&width=%u&height=%u&format=rgb24", PROJECT_NAME, install_id,
             session_id, thumb->width, thumb->height);
    http_post(target, "application/octet-stream", thumb->rgb, (size_t)thumb->width * thumb->height * 3, 15000, NULL, 0);
    __atomic_store_n(&thumb->ready, 0, __ATOMIC_RELEASE);
}

static void *telemetry_main(void *unused)
{
    describe_console();
    (void)unused;
    load_install_id();
    load_server();
    time_t last_resolve = 0, first_frame = 0, last_shot = 0, last_report = 0, last_poll = 0, next_update = 0;
    time_t last_update = 0, asked = 0;
    uint64_t next_live_ms = 0;
    pthread_t sender;
    const bool can_live = pthread_create(&sender, NULL, live_sender, NULL) == 0;
    if (can_live)
        pthread_detach(sender);
    for (;;) {
        const time_t now = time(NULL);
        if (now != asked) { /* the switch works at once, not at the next report */
            asked = now;
            const bool on = reporting_enabled();
            if (on && !reporting)
                last_report = 0;
            if (!on)
                live_until = 0;
            reporting = on;
        }
        const bool live = can_live && live_now();
        const unsigned every = live && report_every > LIVE_REPORT_SECONDS ? LIVE_REPORT_SECONDS : report_every;
        if (!last_report || now - last_report >= (time_t)every) {
            last_report = now;
            if (reporting) {
                if (!server_ip && now - last_resolve >= 60) {
                    last_resolve = now;
                    resolve();
                }
                if (server_ip)
                    report();
            }
        }
        if (!reporting) {
            /* reports are off: so is the update check (and it runs as soon as they are back on) */
            if (__atomic_exchange_n(&ps5kit_update_state, PS5KIT_UPDATE_OFF, __ATOMIC_ACQ_REL) != PS5KIT_UPDATE_OFF)
                __atomic_add_fetch(&ps5kit_update_seq, 1, __ATOMIC_RELEASE);
            next_update = 0;
            __atomic_store_n(&update_wanted, 0, __ATOMIC_RELEASE);
        } else if ((__atomic_exchange_n(&update_wanted, 0, __ATOMIC_ACQ_REL) && now - last_update >= 10) ||
                   now >= next_update) {
            /* the update check: every 30 minutes, or 2 minutes after it could not reach the server */
            if (!server_ip && now - last_resolve >= 60) {
                last_resolve = now;
                resolve();
            }
            last_update = now;
            next_update = now + (server_ip && check_update() ? 1800 : 120);
        }
        if (ps5kit_telemetry_frames && !first_frame)
            first_frame = now;
        if (reporting && server_ip && shot_every && first_frame && !stop_reason &&
            (last_shot ? now - last_shot >= (time_t)shot_every : now - first_frame >= SHOT_FIRST_SECONDS)) {
            last_shot = now;
            send_screenshot();
        }
        if (reporting && server_ip && !live && now - last_poll >= POLL_SECONDS && now - last_report >= POLL_SECONDS) {
            last_poll = now;
            poll_live();
        }
        if (live && reporting && server_ip && first_frame) {
            /* Keeps the average rate when a frame or a report delays one picture, without a burst after a stall. */
            const uint64_t period = live_fps ? 1000u / live_fps : 1000u * live_every;
            const uint64_t t = now_ms();
            if (t >= next_live_ms && take_live_picture())
                next_live_ms = t > next_live_ms + 2 * period ? t + period : next_live_ms + period;
        }
        wait_ms(live ? 5 : 1000);
    }
    return NULL;
}

void ps5kit_telemetry_configure(const Ps5kitTelemetryConfig *config)
{
    cfg = *config;
    if (!cfg.data_dir)
        cfg.data_dir = "/data/ps5kit";
    snprintf(server_file, sizeof server_file, "%s/telemetry-server.txt", cfg.data_dir);
    snprintf(install_file, sizeof install_file, "%s/install-id.txt", cfg.data_dir);
    if (cfg.host && strlen(cfg.host) < sizeof host)
        snprintf(host, sizeof host, "%s", cfg.host);
}

void ps5kit_telemetry_set_log(const char *path)
{
    snprintf(log_path, sizeof log_path, "%s", path ? path : "");
    started = time(NULL);
}

enum { START_AFTER_FRAMES_SECONDS = 30 };

void ps5kit_telemetry_frame(void)
{
    static time_t first_frame;
    static int thread_started;
    ++ps5kit_telemetry_frames;
    if (thread_started)
        return;
    const time_t now = time(NULL);
    if (!first_frame)
        first_frame = now;
    if (now - first_frame < START_AFTER_FRAMES_SECONDS)
        return;
    thread_started = 1;
    random_hex(session_id);
    pthread_t thread;
    if (pthread_create(&thread, NULL, telemetry_main, NULL) == 0)
        pthread_detach(thread);
}

void ps5kit_telemetry_stopped(const char *reason)
{
    stop_reason = reason ? reason : "stopped";
}

void ps5kit_telemetry_final(int closing)
{
    static unsigned char tail[FINAL_TAIL];
    static char json[FINAL_TAIL * 6 + 2048];
    if (!reporting || !server_ip || !install_id[0] || !session_id[0])
        return;
    size_t tail_size = 0;
    if (!closing) {
        const int fd = open(log_path, O_RDONLY);
        if (fd >= 0) {
            /* 1.3.2: the end of the log, where the stop line is. Reading on from the last uploaded byte gave text
             * from near the upload cap after a long session, so stops after hours of play lost their command. */
            off_t from = log_sent;
            const off_t end = lseek(fd, 0, SEEK_END);
            if (end > from + (off_t)sizeof tail)
                from = end - (off_t)sizeof tail;
            const ssize_t got = pread(fd, tail, sizeof tail, from);
            close(fd);
            if (got > 0)
                tail_size = (size_t)got;
        }
    }
    const size_t size = build_report(json, sizeof json, closing ? "closed" : "crashed", "", tail, tail_size);
    if (size)
        http_post("/api/v1/ingest", "application/json", json, size, 1500, NULL, 0);
}
