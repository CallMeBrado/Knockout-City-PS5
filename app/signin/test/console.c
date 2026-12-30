/* The console part itself (koc_ps5.c) on a PC: the app's own libgnutls.prx put in memory and run, sockets of this
 * machine, and a stand-in screen, controller and keyboard driven by a script.
 *   console FOLDER MODULE.flat PICTURES STEP...
 * Steps: a button (U D L R X O S T, or H for the stick held down), =TEXT for the keyboard, ?TEXT to wait for a log
 * line with that in it, @NAME for a picture. */
#include "../koc_net.h"
#include "../koc_ps5.h"
#include "../koc_ui.h"
#include "../../native/ps5log/ps5log_ps5_net.h"
#include "../../native/pw_osk_ps5.h"
#include "../../native/pw_pad_ps5.h"
#include "../../native/pw_videoout_ps5.h"
#include "../../include/prospero_win.h"
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static char **steps; static const char *flat, *pictures; static char logged[20000]; static size_t seen; static const uint8_t *shown;
static int ticks, asked_keyboard, keyboard_polls, idle;

/* ---- the module, and the few system functions whose shapes differ between the console and this machine ------- */
static int zero(void) { return 0; }
static int failed(void) { errno = ENOENT; return -1; }
static void *none(void) { return NULL; }
static int once(int *state, void (*run)(void)) { if (!*state) { *state = 1; run(); } return 0; }
static int clock_get(int id, struct timespec *t) { return clock_gettime(id == 4 ? CLOCK_MONOTONIC : id, t); }
static int opened(const char *path, int flags) { return strcmp(path, "/dev/urandom") ? failed() : open(path, flags & 3); }
static int status_of(int file, unsigned char *s) { (void)file; memset(s, 0, 120); s[9] = 0x20; return 0; }   /* a character device */
static int status_at(const char *path, unsigned char *s) { return strcmp(path, "/dev/urandom") ? failed() : status_of(0, s); }
static void *copy_none(void *d, size_t max, int c, size_t n) { (void)max; memset(d, c, n); return NULL; }
static void unexpected(void) { fprintf(stderr, "a system function that isn't expected\n"); abort(); }
static int threaded; static FILE *errors;
static void *system_function(const char *name)
{
    static const struct { const char *name; void *at; } ours[] = {
        { "__error", __errno_location }, { "__isthreaded", &threaded }, { "__stderrp", &errors }, { "clock_gettime", clock_get }, { "open", opened }, { "fstat", status_of },
        { "stat", status_at }, { "lstat", status_at }, { "fopen", none }, { "fdopen", none }, { "opendir", none }, { "issetugid", zero }, { "memset_s", copy_none }, { "pthread_once", once },
        { "__inet_ntop", inet_ntop }, { "__inet_pton", inet_pton }, { "fcntl", zero },
    };
    for (size_t i = 0; i < sizeof(ours) / sizeof(ours[0]); i++) if (!strcmp(ours[i].name, name)) return ours[i].at;
    if (!strncmp(name, "pthread_mutex", 13) || !strncmp(name, "pthread_cond", 12)) return zero;     /* one thread uses it */
    void *found = dlsym(RTLD_DEFAULT, name);
    return found && strcmp(name, "sendmsg") && strcmp(name, "recv") && strcmp(name, "__srget") ? found : unexpected;
}
static struct { uint64_t va, size; uint32_t flags, bytes; } parts[8]; static uint32_t part_count; static uint8_t *base;
int32_t sceKernelLoadStartModule(const char *path, size_t argc, const void *argv, uint32_t flags, const void *option, int *result)
{
    FILE *f = fopen(flat, "rb"); uint64_t end = 0; uint32_t count; size_t ok = 1; long data[8];
    (void)path; (void)argc; (void)argv; (void)flags; (void)option; errors = stderr;
    if (!f) return (int32_t)0x80020002;
    ok &= fread(&part_count, 4, 1, f);
    for (uint32_t i = 0; i < part_count; i++) { ok &= fread(&parts[i], 24, 1, f); data[i] = ftell(f); fseek(f, parts[i].bytes, SEEK_CUR); if (parts[i].va + parts[i].size > end) end = parts[i].va + parts[i].size; }
    base = mmap(NULL, end + 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    long after = ftell(f);
    for (uint32_t i = 0; i < part_count; i++) { fseek(f, data[i], SEEK_SET); ok &= fread(base + parts[i].va, parts[i].bytes, 1, f); }
    fseek(f, after, SEEK_SET); ok &= fread(&count, 4, 1, f);
    while (count--) {
        struct { uint64_t at; int64_t add; char name[40]; } m; ok &= fread(&m, sizeof(m), 1, f);
        uintptr_t value = (m.name[0] ? (uintptr_t)system_function(m.name) : (uintptr_t)base) + (uintptr_t)m.add; memcpy(base + m.at, &value, 8);
    }
    fclose(f); *result = 0; return ok ? 0x1d0 : -1;
}
int sceKernelGetModuleInfo(int32_t handle, void *info)
{
    uint8_t *b = info; uint64_t size; memcpy(&size, b, 8);
    if (handle != 0x1d0 || size != 0x160) return -1;
    memset(b, 0, 0x160); strcpy((char *)b + 8, "libgnutls.prx"); memcpy(b + 0x148, &part_count, 4);
    for (uint32_t i = 0; i < part_count; i++) { uint64_t at = (uintptr_t)(base + parts[i].va); uint32_t n = (uint32_t)parts[i].size; memcpy(b + 0x108 + 16 * i, &at, 8); memcpy(b + 0x110 + 16 * i, &n, 4); uint32_t f = parts[i].flags, access = (f & 4 ? 1u : 0) | (f & 2) | (f & 1 ? 4u : 0); memcpy(b + 0x114 + 16 * i, &access, 4); }
    return 0;
}

/* ---- network --------------------------------------------------------------------------------- */
int sceNetInit(void) { return 0; }
int sceNetPoolCreate(const char *n, int s, int f) { (void)n; (void)s; (void)f; return 3; }
int sceNetPoolDestroy(int p) { return p == 3 ? 0 : -1; }
int sceNetResolverCreate(const char *n, int p, int f) { (void)n; (void)f; return p == 3 ? 4 : -1; }
int sceNetResolverDestroy(int r) { return r == 4 ? 0 : -1; }
int sceNetResolverStartNtoa(int r, const char *name, struct in_addr *a, int t, int again, int f)
{
    struct addrinfo want = { .ai_family = AF_INET }, *got; (void)r; (void)t; (void)again; (void)f;
    if (getenv("KOC_TEST_OFFLINE") || getaddrinfo(name, NULL, &want, &got)) return (int)0x804101e3;
    *a = ((struct sockaddr_in *)(void *)got->ai_addr)->sin_addr; freeaddrinfo(got); return 0;
}
int sceNetRecv(int s, void *d, size_t n, int f) { return (int)recv(s, d, n, f); }
int *sceNetErrnoLoc(void) { return __errno_location(); }
int ps5log_ps5_socket(int d, int t, int p) { return socket(d, t, p); }
int ps5log_ps5_connect(int s, const struct sockaddr *a, socklen_t n)
{
    struct sockaddr_in to; memcpy(&to, a, sizeof(to)); (void)n;
    if (getenv("KOC_TEST_PORT")) { to.sin_addr.s_addr = htonl(INADDR_LOOPBACK); to.sin_port = htons((uint16_t)atoi(getenv("KOC_TEST_PORT"))); }
    memset(to.sin_zero, 0, 8); return connect(s, (struct sockaddr *)&to, sizeof(to));
}
long ps5log_ps5_send(int s, const void *d, size_t n, int f) { (void)f; return send(s, d, n, MSG_NOSIGNAL); }
int ps5log_ps5_getsockopt(int s, int l, int o, void *v, socklen_t *n) { return getsockopt(s, l, o, v, n); }
int ps5log_ps5_close(int s) { return close(s); }
int ps5log_ps5_fcntl(int s, int c, ...) { va_list a; va_start(a, c); int f = va_arg(a, int); va_end(a); return fcntl(s, c, f); }
/* One at a time, as on the console. */
int ps5log_ps5_poll(struct pollfd *p, unsigned long n, int t) { if (n != 1) { errno = EINVAL; return -1; } return poll(p, n, t); }

/* ---- screen, controller, keyboard ------------------------------------------------------------ */
int pw_videoout_ps5_open(PwVideoOutPs5 *v) { (void)v; return getenv("KOC_TEST_NO_VIDEO") ? PW_ERR_STATE : PW_OK; }
int pw_videoout_ps5_close(PwVideoOutPs5 *v) { (void)v; return PW_OK; }
int pw_videoout_ps5_present(PwVideoOutPs5 *v, const PwPresentView *view) { (void)v; shown = view->pixels; idle = 0; return view->width == 1920 && view->bytes == 1920 * 1080 * 4 ? PW_OK : PW_ERR_STATE; }
int pw_pad_ps5_platform_ops(PwPadPs5Ops *o) { memset(o, 0, sizeof(*o)); return PW_OK; }
int pw_pad_ps5_open(PwPadPs5 *p, const PwPadPs5Ops *o, const PwPadKeyMap *m, size_t n) { (void)o; memset(p, 0, sizeof(*p)); return m && n == 1 ? PW_OK : PW_ERR_STATE; }
int pw_pad_ps5_close(PwPadPs5 *p) { (void)p; return PW_OK; }
int pw_pad_ps5_read(PwPadPs5 *p)
{
    static const char keys[] = "UDLRXOST"; static const uint32_t masks[] = { KOC_UP, KOC_DOWN, KOC_LEFT, KOC_RIGHT, KOC_CROSS, KOC_CIRCLE, KOC_SQUARE, KOC_TRIANGLE };
    const char *step = *steps, *at;
    p->core.previous_buttons = 0; p->left_stick.x = p->left_stick.y = 128; p->intercepted = asked_keyboard; idle++;
    if (asked_keyboard) {                      /* the button that opened it is let go; then Cross is pressed, for the keyboard */
        if (step && strchr(keys, *step)) { steps++; ticks = 0; }
        p->core.previous_buttons = KOC_CROSS; return PW_OK;
    }
    if (!step || *step == '=') return PW_OK;
    if (*step == '?') { char *hit = strstr(logged + seen, step + 1); if (hit) { seen = (size_t)(hit - logged) + strlen(step + 1); steps++; } return PW_OK; }
    if (*step == '@') {
        if (idle < 4 || !shown) return PW_OK;
        char path[300]; snprintf(path, sizeof(path), "%s/%s.raw", pictures, step + 1);
        FILE *f = fopen(path, "wb"); fwrite(shown, 4, 1920 * 1080, f); fclose(f); steps++; return PW_OK;
    }
    if (++ticks <= 3) { if (*step == 'H') p->left_stick.y = 250; else if ((at = strchr(keys, *step))) p->core.previous_buttons = masks[at - keys]; }
    else if (ticks > 6) { ticks = 0; steps++; }
    return PW_OK;
}
const char *pw_result_name(int s) { return s == PW_OK ? "ok" : "failed"; }
static const PwOskPs5Ops osk_ops;
const PwOskPs5Ops *pw_osk_ps5_system_ops(void (*log)(const char *)) { (void)log; return &osk_ops; }
int pw_osk_ps5_open(PwOskPs5 *k, const PwOskPs5Ops *o, int32_t u) { (void)k; (void)o; (void)u; return getenv("KOC_TEST_NO_KEYBOARD") ? PW_ERR_STATE : PW_OK; }
int pw_osk_ps5_show(PwOskPs5 *k, const char *title) { (void)k; printf("keyboard: %s\n", title); asked_keyboard = 1; keyboard_polls = 0; return PW_OK; }
int pw_osk_ps5_poll(PwOskPs5 *k, char *text, size_t n)
{
    (void)k; if (++keyboard_polls < 10) return 0;
    asked_keyboard = 0; text[0] = 0;
    if (*steps && **steps == '=') { snprintf(text, n, "%s", *steps + 1); steps++; }
    return 1;
}
void pw_osk_ps5_close(PwOskPs5 *k) { (void)k; }

static void note(const char *line) { size_t n = strlen(logged); snprintf(logged + n, sizeof(logged) - n, "%s\n", line); }
static void tick(void) { static int left = 2500; if (!--left) { printf("%sstuck at step %s\n", logged, *steps ? *steps : "(end)"); fflush(stdout); _exit(3); } }
int main(int argc, char **argv)
{
    char line[720], where[300]; if (argc < 4) return 2;
    snprintf(where, sizeof(where), "%s", getenv("KOC_TEST_NO_MODULE") ? "/nowhere" : argv[1]);
    const KocStart start = { argv[1], { "/nowhere", where }, "-username=Player1 -backend=172.30.0.106:23600 -lang=en", note, tick };
    flat = argv[2]; pictures = argv[3]; steps = argv + 4;
    int shown_screen = koc_start_screen(&start), took = koc_start_take(argv[1], line, sizeof(line));
    printf("%sscreen=%d start=%d %s\nagain=%d\n", logged, shown_screen, took, line, koc_start_take(argv[1], line, sizeof(line)));
    return 0;
}
