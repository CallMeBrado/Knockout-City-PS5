#include "koc_picture.h"
#include "koc_port.h"
#include "koc_ps5.h"
#include "koc_gnutls.h"
#include "koc_game.h"
#include "koc_net.h"
#include "koc_roots.h"
#include "koc_ui.h"
#include "../native/ps5log/ps5log_ps5_net.h"
#include "../native/pw_osk_ps5.h"
#include "../native/pw_pad_ps5.h"
#include "../native/pw_videoout_ps5.h"
#include "../include/prospero_win.h"
#include "../src/pw_present.h"
#include "../wine/ps5/pw_wine_prx.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int sceNetInit(void);
int sceNetPoolCreate(const char *name, int size, int flags);
int sceNetPoolDestroy(int pool);
int sceNetResolverCreate(const char *name, int pool, int flags);
int sceNetResolverDestroy(int resolver);
int sceNetResolverStartNtoa(int resolver, const char *name, struct in_addr *address, int timeout_us, int retries, int flags);
int sceNetRecv(int, void *, size_t, int);
int *sceNetErrnoLoc(void);
int sceSystemServicePowerTick(void);
int32_t sceKernelLoadStartModule(const char *path, size_t argc, const void *argv, uint32_t flags, const void *option, int *result);
int sceKernelGetModuleInfo(int32_t handle, void *info);

enum { TICK_US = 8000, WORKER_STACK = 1 << 20 };
static const KocStart *start;

__attribute__((format(printf, 1, 2))) static void say(const char *format, ...)
{
    char line[200]; va_list list;
    if (!start || !start->log) return;
    va_start(list, format); vsnprintf(line, sizeof(line), format, list); va_end(list);
    start->log(line);
}

void koc_net_say(const char *line) { say("%s", line); }

static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }

/* ---- sockets --------------------------------------------------------------------------------- */

static int resolve(const char *host, struct in_addr *address)
{
    int pool, resolver, status = -1;
    (void)sceNetInit();             /* only the first call does anything */
    if ((pool = sceNetPoolCreate("koc-start", 0x4000, 0)) < 0) return pool;
    if ((resolver = sceNetResolverCreate("koc-start", pool, 0)) >= 0) {
        status = sceNetResolverStartNtoa(resolver, host, address, 4000000, 2, 0);
        (void)sceNetResolverDestroy(resolver);
    }
    (void)sceNetPoolDestroy(pool);
    return status;
}

static int ready(int socket, short what, int timeout)
{
    struct pollfd one = { socket, what, 0 };
    int status = ps5log_ps5_poll(&one, 1, timeout);
    return status > 0 ? 0 : status == 0 ? KOC_NET_TIMEOUT : -1;
}

int koc_socket_open(const char *host, int port, int timeout)
{
    struct sockaddr_in to;
    int s, status, failed = 0, big = 512 << 10;
    socklen_t length = sizeof(failed);

    memset(&to, 0, sizeof(to));
    to.sin_len = sizeof(to); to.sin_family = AF_INET; to.sin_port = htons((uint16_t)port);
    if ((status = resolve(host, &to.sin_addr)) < 0) { say("name lookup rc=0x%08x", (unsigned)status); return KOC_NET_NAME; }
    if ((s = ps5log_ps5_socket(AF_INET, SOCK_STREAM, 0)) < 0) { say("socket errno=%d", errno); return KOC_NET_CONNECT; }
    if (ps5log_ps5_fcntl(s, F_SETFL, O_NONBLOCK) < 0) say("non-blocking errno=%d", errno);
    (void)ps5log_ps5_setsockopt(s, SOL_SOCKET, SO_RCVBUF, &big, sizeof(big));     /* the download needs it to be fast */
    if (ps5log_ps5_connect(s, (const struct sockaddr *)&to, sizeof(to)) < 0) {
        status = errno == EINPROGRESS || errno == EWOULDBLOCK ? ready(s, POLLOUT, timeout) : -1;
        if (!status && (ps5log_ps5_getsockopt(s, SOL_SOCKET, SO_ERROR, &failed, &length) < 0 || failed)) status = -1;
        if (status) { say("connect errno=%d error=%d", errno, failed); ps5log_ps5_close(s); return status == KOC_NET_TIMEOUT ? KOC_NET_TIMEOUT : KOC_NET_CONNECT; }
    }
    return s;
}

long koc_socket_read(int s, void *data, size_t size, int timeout)
{
    for (;;) {
        int status = ready(s, POLLIN, timeout), got;
        if (status) return status;
        if ((got = sceNetRecv(s, data, size, 0)) >= 0) return got;
        if (*sceNetErrnoLoc() != EAGAIN && *sceNetErrnoLoc() != EINTR) return -1;
    }
}

long koc_socket_write(int s, const void *data, size_t size, int timeout)
{
    for (;;) {
        int status = ready(s, POLLOUT, timeout);
        long sent;
        if (status) return status;
        if ((sent = ps5log_ps5_send(s, data, size, 0)) >= 0) return sent;
        if (errno != EAGAIN && errno != EINTR) return -1;
    }
}

void koc_socket_close(int s) { (void)ps5log_ps5_close(s); }

/* ---- the app's own GnuTLS -------------------------------------------------------------------- */

/* The module's table of names holds only what Wine uses. The rest is found by its distance from the module's
 * start, which koc_gnutls.h has from the same file; the names in the table show that it is the same file. */
static struct { uintptr_t base; PwPrxSegment segments[PW_PRX_MAX_SEGMENTS]; uint32_t count; } module;

static void *find(void *context, const char *name)
{
    (void)context;
    for (size_t i = 0; i < sizeof(koc_gnutls) / sizeof(koc_gnutls[0]); i++)
        if (!strcmp(koc_gnutls[i].name, name)) return (void *)(module.base + koc_gnutls[i].at);
    return NULL;
}

static int load_gnutls(const char *folder)
{
    union { uint64_t size; uint8_t bytes[PW_PRX_MODULE_INFO_BYTES]; } info;
    const PwPrxDescriptor *table = NULL;
    int (*module_start)(size_t, const void *);
    char path[256];
    int32_t handle;
    int result = 0, same = 0;

    snprintf(path, sizeof(path), "%s/libgnutls.prx", folder);
    if (access(path, R_OK)) return -1;
    handle = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, &result);
    if (handle <= 0) { say("gnutls load=0x%08x", (unsigned)handle); return -1; }
    memset(&info, 0, sizeof(info)); info.size = sizeof(info.bytes);
    if (sceKernelGetModuleInfo(handle, &info) < 0) { say("gnutls no module info"); return -1; }
    info.size = sizeof(info.bytes);             /* the console clears it */
    if (pw_prx_parse_module_info(&info, NULL, module.segments, &module.count) != PW_PRX_OK ||
        pw_prx_find_descriptor(module.segments, module.count, &table) != PW_PRX_OK) { say("gnutls no table"); return -1; }
    for (size_t i = 0; i < sizeof(koc_gnutls) / sizeof(koc_gnutls[0]); i++) {
        uintptr_t at = (uintptr_t)pw_prx_lookup(table, koc_gnutls[i].name);
        if (!at) continue;
        if (!same) module.base = at - koc_gnutls[i].at;
        if (at - koc_gnutls[i].at != module.base) { say("gnutls is another build: %s", koc_gnutls[i].name); return -1; }
        same++;
    }
    for (size_t i = 0; i < sizeof(koc_gnutls) / sizeof(koc_gnutls[0]); i++) {
        uintptr_t at = module.base + koc_gnutls[i].at, from = (uintptr_t)module.segments[0].address;
        if (at < from || at - from >= module.segments[0].size) { say("gnutls %s is outside the module", koc_gnutls[i].name); return -1; }
    }
    if (same < KOC_GNUTLS_NAMED) { say("gnutls only %d of %d names", same, KOC_GNUTLS_NAMED); return -1; }
    /* The console doesn't run the module's start; Wine's loader calls it the same way. */
    module_start = (int (*)(size_t, const void *))(uintptr_t)pw_prx_lookup(table, "module_start");
    if (module_start) (void)module_start(0, NULL);
    return 0;
}

int koc_net_ready(void)
{
    static pthread_mutex_t once = PTHREAD_MUTEX_INITIALIZER;
    static int done;
    int status = 0;
    pthread_mutex_lock(&once);
    if (!done) {
        uint64_t began = now_ms();
        static int loaded;
        for (int i = 0; i < 2 && !loaded; i++) if (start->runtimes[i]) loaded = !load_gnutls(start->runtimes[i]);
        status = loaded ? koc_net_open(find, NULL, koc_roots, sizeof(koc_roots) - 1) : -1;
        say("secure connection status=%d detail=%d ms=%u", status, koc_net_detail(), (unsigned)(now_ms() - began));
        done = !status;                         /* the module may load the next time */
    }
    pthread_mutex_unlock(&once);
    return status;
}

/* ---- requests, one at a time, on their own thread -------------------------------------------- */

static atomic_int finished;

static void *work(void *opaque)
{
    static const char *const names[] = { "-", "servers", "login", "register", "key" };
    KocRequest *request = opaque;
    uint64_t began = now_ms();

    (void)koc_net_ready();                      /* without it, the request itself says so */
    koc_ui_run(request);
    say("request=%s result=%d detail=%d count=%d ms=%u", names[request->ask], request->result, request->detail, request->count, (unsigned)(now_ms() - began));
    atomic_store(&finished, 1);
    return NULL;
}

static int run(KocRequest *request)
{
    pthread_attr_t attributes;
    pthread_t thread;
    int status;

    atomic_store(&finished, 0);
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, WORKER_STACK);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    status = pthread_create(&thread, &attributes, work, request);
    pthread_attr_destroy(&attributes);
    return status;
}

/* ---- from one process to the next ------------------------------------------------------------ */

static void place(char *path, size_t size, const char *folder, const char *name) { snprintf(path, size, "%s/%s", folder, name); }

static int leave(const char *folder, const char *line)
{
    char path[256]; size_t left = strlen(line); int file;
    place(path, sizeof(path), folder, "koc-start"); (void)unlink(path);
    if ((file = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600)) < 0) return -1;
    while (left) { ssize_t wrote = write(file, line, left); if (wrote <= 0) break; line += wrote; left -= (size_t)wrote; }
    if (close(file) || left) { (void)unlink(path); return -1; }
    return 0;
}

int koc_start_take(const char *folder, char *line, size_t size)
{
    char path[256]; size_t used = 0; ssize_t got; int file;
    place(path, sizeof(path), folder, "koc-start");
    if ((file = open(path, O_RDONLY)) < 0) return 0;
    while (used + 1 < size && (got = read(file, line + used, size - 1 - used)) > 0) used += (size_t)got;
    line[used] = 0; close(file); (void)unlink(path);
    if (!strncmp(line, "-username=", 10) && used + 1 < size) return 1;
    line[0] = 0; return 0;
}

static void mark(const char *folder, const char *name)
{
    char path[256]; int file;
    place(path, sizeof(path), folder, name);
    if ((file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600)) >= 0) (void)close(file);
}

void koc_start_again(const char *folder) { mark(folder, "koc-again"); }

/* The graphics driver asks the TV for 120 Hz when this file says so (build-app.py points it here); a TV that can't
 * stays at 60. The game's own settings then offer both. */
void koc_start_display(void)
{
    static const char says[] = "{ \"attribute3\": 524352 }\n";
    int file;
    if (!access("/data/PPSA94050/hz.json", R_OK)) return;
    (void)mkdir("/data/PPSA94050", 0777);
    if ((file = open("/data/PPSA94050/hz.json", O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0) return;
    (void)!write(file, says, sizeof(says) - 1); (void)close(file);
}

/* ---- the screen ------------------------------------------------------------------------------ */

/* Runs the import or the download while its screen is up, and tells the screen how it goes. */
static void get_game(KocUi *ui, uint64_t now)
{
    static KocGetting running;
    static uint64_t looked, ticked;
    static KocImport import; static KocSteam steam;
    KocDrive drive, drives[KOC_DRIVES_MAX];
    KocGetting want = koc_ui_getting(ui, &drive);

    if (running != want) {
        if (running == KOC_GET_STEAM) koc_steam_stop();
        if (running == KOC_GET_IMPORT) koc_import_stop();
        running = KOC_GET_NOTHING;
        if (want == KOC_GET_DRIVES) { running = want; looked = 0; }
        /* A download that was stopped takes a moment to end, and only one of them may write to the files. */
        if (want == KOC_GET_STEAM && !koc_steam_start(&drive)) { running = want; say("steam onto %s", drive.mount); }
        if (want == KOC_GET_IMPORT && !koc_steam_busy()) { running = want; say("import onto %s status=%d", drive.mount, koc_import_start(&drive)); }
    }
    if (running == KOC_GET_DRIVES && now >= looked) { looked = now + 1000; koc_ui_drives(ui, drives, koc_game_drives(drives)); }
    if (running == KOC_GET_IMPORT) { koc_import_poll(&import); koc_ui_import(ui, &import); }
    if (running == KOC_GET_STEAM) { koc_steam_poll(&steam); koc_ui_steam(ui, &steam); }
    /* The console would go to sleep: nobody presses anything for an hour. */
    if ((running == KOC_GET_IMPORT || running == KOC_GET_STEAM) && now >= ticked) { ticked = now + 30000; (void)sceSystemServicePowerTick(); }
}

static void keyboard_log(const char *line) { say("keyboard %s", line); }

/* The arrows, or the left stick pushed that way. */
static uint32_t buttons(const PwPadPs5 *pad)
{
    uint32_t held = pad->core.previous_buttons;
    int x = pad->left_stick.x - 128, y = pad->left_stick.y - 128, ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax > 70 || ay > 70) held |= ax > ay ? (x < 0 ? KOC_LEFT : KOC_RIGHT) : (y < 0 ? KOC_UP : KOC_DOWN);
    return held & (KOC_UP | KOC_DOWN | KOC_LEFT | KOC_RIGHT | KOC_CROSS | KOC_CIRCLE | KOC_SQUARE | KOC_TRIANGLE | KOC_OPTIONS);
}

static void picture_from_menu(const char *folder)
{
    const int picture = koc_port_picture_take(folder);
    if (picture >= 0) say("picture preset=%d status=%d", picture, koc_picture_set(folder, (KocPicture)picture));
}

int koc_start_screen(const KocStart *asked)
{
    static const PwPadKeyMap map[] = { { KOC_CROSS, 0x20, 0, 0, "cross" } };
    static PwVideoOutPs5 video;
    static PwPadPs5 pad;
    static PwOskPs5 osk;
    static KocUi ui;
    static char typed[PW_OSK_PS5_TEXT * 4];
    const size_t bytes = (size_t)KOC_WIDTH * KOC_HEIGHT * 4;
    uint32_t *pixels, *scenery;
    PwPadPs5Ops pad_ops;
    char path[256], game[KOC_FOLDER];
    int video_status, pad_status, osk_status = PW_ERR_STATE, running = 0, keyboard = 0, muted = 1, again, private;
    uint64_t pad_again = 0;
    uint32_t held_before = 0;

    start = asked;
    koc_port_start_screen(asked->folder);
    picture_from_menu(asked->folder);
    place(path, sizeof(path), asked->folder, "koc-start"); (void)unlink(path);
    place(path, sizeof(path), asked->folder, "koc-again"); again = !unlink(path);
    place(path, sizeof(path), asked->folder, "koc-private"); private = !access(path, F_OK);
    place(path, sizeof(path), asked->folder, "koc-skip");
    if (!unlink(path) && koc_game_find(game)) { say("skipped: the start options are the profile's"); return 0; }
    /* The title's heap is small: the pictures get pages of their own. */
    pixels = mmap(NULL, 2 * bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (pixels == MAP_FAILED) { say("no memory for the picture"); return 0; }
    scenery = pixels + bytes / 4;
    if ((video_status = pw_videoout_ps5_open(&video)) != PW_OK) { say("video=%s", pw_result_name(video_status)); munmap(pixels, 2 * bytes); return 0; }
    pad_status = pw_pad_ps5_platform_ops(&pad_ops);
    if (pad_status == PW_OK) pad_status = pw_pad_ps5_open(&pad, &pad_ops, map, 1);
    if (pad_status == PW_OK) osk_status = pw_osk_ps5_open(&osk, pw_osk_ps5_system_ops(keyboard_log), pad.user_id);
    koc_ui_open(&ui, asked->folder, asked->arguments);
    if (!koc_game_find(game)) { say("the game isn't here yet"); koc_ui_need_game(&ui); }
    else if (again) { say("back after an update private=%d", private); koc_ui_again(&ui, private); }
    say("screen pad=%s keyboard=%s signed_in=%d", pw_result_name(pad_status), pw_result_name(osk_status), ui.account.name[0] != 0);

    for (;;) {
        uint64_t now = now_ms();
        uint32_t held = 0;
        KocRequest *request;
        const uint32_t *menu = NULL;
        uint32_t menu_width = 0, menu_height = 0;
        int changed = 0;

        if (asked->tick) asked->tick();
        if (pad_status != PW_OK && now >= pad_again) {
            pad_again = now + 1000;
            pad_status = pw_pad_ps5_platform_ops(&pad_ops);
            if (pad_status == PW_OK) pad_status = pw_pad_ps5_open(&pad, &pad_ops, map, 1);
        }
        if (pad_status == PW_OK && pw_pad_ps5_read(&pad) == PW_OK) held = buttons(&pad);
        /* What was pressed for the keyboard, or before this screen, isn't meant for it: wait until all is let go. */
        if (keyboard || (pad_status == PW_OK && pad.intercepted)) muted = 1;
        else if (!held) muted = 0;
        if (!muted && (held & ~held_before & KOC_OPTIONS) && !keyboard && !running) koc_port_open();
        held_before = held;
        {
            /* The app's settings, over the screen; the stick is in held already. */
            const KocPortPad menu_pad = { muted ? 0 : held, 128, 128 };
            if (koc_port_tick(&menu_pad, now)) { held = 0; koc_ui_pad(&ui, 0, now); }
            else koc_ui_pad(&ui, muted ? 0 : held & ~(uint32_t)KOC_OPTIONS, now);
            menu = koc_port_panel(&menu_width, &menu_height, &changed);
            if (changed) ui.dirty = 1;
        }

        if (koc_ui_keyboard(&ui) && !keyboard) {
            if (osk_status == PW_OK && pw_osk_ps5_show(&osk, koc_ui_keyboard(&ui)) == PW_OK) keyboard = 1;
            else koc_ui_no_keyboard(&ui);
        } else if (keyboard) {
            int status = pw_osk_ps5_poll(&osk, typed, sizeof(typed));
            if (status) { keyboard = 0; koc_ui_typed(&ui, status > 0 && typed[0] ? typed : NULL); memset(typed, 0, sizeof(typed)); }
        }

        get_game(&ui, now);
        if (running && atomic_load(&finished)) { running = 0; koc_ui_answer(&ui); }
        if (!running && (request = koc_ui_request(&ui))) {
            if (!run(request)) running = 1;
            else { request->result = KOC_NET_SETUP; koc_ui_answer(&ui); }
        }

        if (ui.start[0] && leave(asked->folder, ui.start)) { say("start options not kept errno=%d", errno); koc_ui_not_kept(&ui); }
        if (ui.dirty) {
            const uint32_t left = (KOC_WIDTH - menu_width) / 2, top = (KOC_HEIGHT - menu_height) / 2;
            const PwPresentView view = { (const uint8_t *)pixels, KOC_WIDTH, KOC_HEIGHT, KOC_WIDTH * 4, (uint32_t)bytes };
            int status;
            koc_ui_draw(&ui, pixels, scenery);
            for (uint32_t y = 0; menu && y < menu_height; y++) memcpy(pixels + (top + y) * KOC_WIDTH + left, menu + y * menu_width, menu_width * 4);
            if ((status = pw_videoout_ps5_present(&video, &view)) != PW_OK) say("present=%s", pw_result_name(status));
        }
        if (ui.start[0]) break;
        usleep(TICK_US);
    }
    for (int i = 0; i < 100 && koc_steam_busy(); i++) usleep(100000);
    picture_from_menu(asked->folder);
    say("done private=%d", ui.screen == KOC_SCREEN_PRIVATE);
    if (ui.screen == KOC_SCREEN_PRIVATE) mark(asked->folder, "koc-private");
    else { place(path, sizeof(path), asked->folder, "koc-private"); (void)unlink(path); }
    memset(&ui, 0, sizeof(ui));
    if (osk_status == PW_OK) pw_osk_ps5_close(&osk);
    if (pad_status == PW_OK) (void)pw_pad_ps5_close(&pad);
    (void)pw_videoout_ps5_close(&video);
    munmap(pixels, 2 * bytes);
    return 1;
}
