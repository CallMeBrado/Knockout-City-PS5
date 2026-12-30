#include "koc_port.h"
#include "koc_api.h"
#include "koc_overlay.h"
#include "koc_scrub.h"
#include "ps5kit/menu.h"
#include "ps5kit/osk.h"
#include "ps5kit/pad.h"
#include "ps5kit/telemetry.h"
#include <fcntl.h>
#include <immintrin.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define DATA "/data/PPSA94050"          /* beside hz.json: it outlives an update of the app */
#define SETTINGS DATA "/port-settings.ini"
#define REPORT DATA "/report.log"
#define SEEN DATA "/menu-seen"

enum { L3 = 0x2, R3 = 0x4, OPTIONS = 0x8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, CIRCLE = 0x2000, CROSS = 0x4000,
       HOLD_MS = 500, NOTICE_MS = 8000, REPORT_CAP = 4 << 20 };

static char folder[200];
static int in_game;
static KocOverlay overlay = { .magic = KOC_OVERLAY_MAGIC };
static uint32_t *panel;

/* ---- the settings ------------------------------------------------------------------------------ */

static const int picture_values[] = { -1, 0, 1, 2 };
static const char *const picture_names[] = { "Keep as it is", "FPS", "Performance", "Quality" };
static const char *const go[] = { "Go" };
static Ps5kitSettingDef defs[8];
static Ps5kitSettings settings;
static Ps5kitMenu menu;
static int is_open, muted, redraw, again;
static atomic_int logs_on;
static uint64_t combo_from, notice_until, first_frame;
static uint32_t buttons_before;
static int introduced;

static void picture_leave(int picture)
{
    char path[256]; FILE *file;
    snprintf(path, sizeof(path), "%s/koc-picture", folder);
    if (picture < 0) { (void)unlink(path); return; }
    if ((file = fopen(path, "w"))) { fprintf(file, "%d\n", picture); fclose(file); }
}

int koc_port_picture_take(const char *from)
{
    char path[256], text[8] = ""; FILE *file; int picture;
    snprintf(path, sizeof(path), "%s/koc-picture", from);
    if (!(file = fopen(path, "r"))) return -1;
    picture = fgets(text, sizeof(text), file) && text[0] >= '0' && text[0] <= '2' ? text[0] - '0' : -1;
    fclose(file); (void)unlink(path);
    return picture;
}

static void use(void)
{
    __atomic_store_n(&overlay.show_fps, (uint32_t)ps5kit_settings_get(&settings, "fps_counter"), __ATOMIC_RELEASE);
    atomic_store(&logs_on, ps5kit_settings_get(&settings, "anonymous_logs"));
}

static void load(const char *from, int game)
{
    unsigned n = 0;
    snprintf(folder, sizeof(folder), "%s", from);
    in_game = game;
    (void)mkdir(DATA, 0777);
    defs[n++] = (Ps5kitSettingDef){ .key = "picture", .label = "Picture preset", .kind = PS5KIT_SETTING_CHOICE, .def = -1, .values = picture_values,
                                    .names = picture_names, .count = 4, .restart = true };
    if (game) defs[n++] = (Ps5kitSettingDef){ .key = "restart", .label = "Restart the game", .kind = PS5KIT_SETTING_ACTION, .names = go,
                                    .note = "Closes the game and joins the same server again" };
    if (game) defs[n++] = (Ps5kitSettingDef){ .key = "servers", .label = "Change server", .kind = PS5KIT_SETTING_ACTION, .names = go,
                                    .note = "Closes the game and goes to the start screen" };
    defs[n++] = ps5kit_setting_fps_counter;
    defs[n] = ps5kit_setting_anonymous_logs; defs[n++].note = "Logs and pictures of the game, to fix problems";
    defs[n] = ps5kit_setting_notifications; defs[n++].note = "Messages about updates and problems";
    ps5kit_settings_init(&settings, defs, n);
    ps5kit_settings_load(&settings, SETTINGS);
    (void)ps5kit_settings_set(&settings, "picture", -1);     /* a preset is used once, at the next start */
    use();
    if (!panel) {
        panel = mmap(NULL, (size_t)KOC_PANEL_WIDTH * KOC_PANEL_HEIGHT * 4, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (panel == MAP_FAILED) panel = NULL;
    }
    overlay.pixels = (uint64_t)(uintptr_t)panel;
}

/* ---- the picture over the game ------------------------------------------------------------------ */

static void draw(uint32_t show, const char *notice)
{
    uint32_t screen = in_game ? __atomic_load_n(&overlay.screen_height, __ATOMIC_ACQUIRE) : 1080, width, height;
    if (!panel || !screen) return;
    screen /= koc_overlay_scale(screen);
    height = screen * 86 / 100; if (height > KOC_PANEL_HEIGHT) height = KOC_PANEL_HEIGHT;
    width = height * 40 / 39; if (width > KOC_PANEL_WIDTH) width = KOC_PANEL_WIDTH;
    if (show == 2) { width = width * 9 / 10; height = width * 170 / 1600; }
    __atomic_add_fetch(&overlay.sequence, 1, __ATOMIC_ACQ_REL);
    overlay.width = width; overlay.height = height;
    if (show == 2) ps5kit_notice_draw("Knockout City for PS5", notice, (uint8_t *)panel, width, height, true);
    else ps5kit_menu_draw(&menu, (uint8_t *)panel, width, height, true);
    __atomic_add_fetch(&overlay.sequence, 1, __ATOMIC_ACQ_REL);
    __atomic_store_n(&overlay.show, show, __ATOMIC_RELEASE);
    redraw = 1;
}

void koc_port_open(void)
{
    if (is_open || !panel) return;
    ps5kit_menu_init(&menu, &settings, "PS5 settings", true);
    menu.show_updates = in_game != 0;
    menu.version = KOC_VERSION;
    menu.update_how = "Update Knockout City in RecompStore.";
    menu.hint = "Version " KOC_VERSION;
    is_open = 1; notice_until = 0;
    muted = 1; buttons_before = 0;          /* what opened it has to be let go first */
    draw(1, NULL);
}

static void shut(void)
{
    const int was = ps5kit_settings_get(&settings, "picture"), now = ps5kit_settings_get(&menu.values, "picture");
    settings = menu.values;
    if (now != was) picture_leave(now);
    (void)ps5kit_settings_save(&settings, SETTINGS, "Knockout City for PS5: its own settings");
    use();
    is_open = 0; muted = 1; redraw = 1;
    __atomic_store_n(&overlay.show, 0, __ATOMIC_RELEASE);
    if (in_game && !introduced) { FILE *file = fopen(SEEN, "w"); if (file) fclose(file); introduced = 1; }
}

static uint32_t kit_buttons(uint32_t held)
{
    return (held & CROSS ? PS5KIT_PAD_CROSS : 0) | (held & CIRCLE ? PS5KIT_PAD_CIRCLE : 0) | (held & OPTIONS ? PS5KIT_PAD_OPTIONS : 0) |
           (held & LEFT ? PS5KIT_PAD_LEFT : 0) | (held & RIGHT ? PS5KIT_PAD_RIGHT : 0) | (held & UP ? PS5KIT_PAD_UP : 0) | (held & DOWN ? PS5KIT_PAD_DOWN : 0);
}

static void reports(uint64_t now)
{
    static uint32_t frames;
    static uint64_t from;
    const uint32_t latest = __atomic_load_n(&overlay.frames, __ATOMIC_ACQUIRE);
    char text[128];
    if (latest != frames) {
        frames = latest;
        if (!first_frame) first_frame = now;
        ps5kit_telemetry_fps = __atomic_load_n(&overlay.fps, __ATOMIC_RELAXED);
        ps5kit_telemetry_frame();
    }
    if (is_open || !first_frame) return;
    if (notice_until && now >= notice_until) { notice_until = 0; __atomic_store_n(&overlay.show, 0, __ATOMIC_RELEASE); }
    if (notice_until || now - from < 1000) return;
    from = now;
    if (!introduced && now - first_frame > 10000) {
        introduced = 1;
        draw(2, "Hold L3 and R3 together for the PS5 settings"); notice_until = now + NOTICE_MS;
    } else if (ps5kit_settings_get(&settings, "notifications") && ps5kit_settings_get(&settings, "anonymous_logs") &&
               ps5kit_notice_take(text, sizeof(text))) {
        draw(2, text); notice_until = now + NOTICE_MS;
    }
}

int koc_port_tick(const KocPortPad *pad, uint64_t now)
{
    static unsigned updates;
    if (in_game) reports(now);
    if (is_open) {
        const uint32_t buttons = kit_buttons(pad->held);
        bool changed = false;
        /* The stick: the menu wants up above 0. */
        const int closed = !muted && ps5kit_menu_input(&menu, buttons, buttons_before, ((int)pad->lx - 128) * 255, (128 - (int)pad->ly) * 255, now, &changed) == PS5KIT_MENU_CLOSED;
        if (muted && !pad->held) muted = 0;
        buttons_before = buttons;
        if (menu.action >= 0) {
            again = !strcmp(defs[menu.action].key, "restart") ? KOC_AGAIN_SERVER : KOC_AGAIN_START;
            menu.action = -1;
            shut();
        } else if (closed) shut();
        else if (changed || updates != ps5kit_update_seq) { updates = ps5kit_update_seq; draw(1, NULL); }
        return 1;
    }
    if (muted) {
        if (pad->held) return 1;
        muted = 0;
    }
    if (in_game && (pad->held & (L3 | R3)) == (L3 | R3) && first_frame) {
        if (!combo_from) combo_from = now;
        if (now - combo_from >= HOLD_MS) { combo_from = 0; koc_port_open(); return is_open; }
    } else combo_from = 0;
    return 0;
}

const uint32_t *koc_port_panel(uint32_t *width, uint32_t *height, int *changed)
{
    *changed = redraw; redraw = 0;
    *width = overlay.width; *height = overlay.height;
    return is_open ? panel : NULL;
}

int koc_port_again(void) { return again; }

/* ---- the reports --------------------------------------------------------------------------------- */

/* Lines wait here for a thread of their own to write them: the ones who log are the game's threads. */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER, file_lock = PTHREAD_MUTEX_INITIALIZER;
static char waiting[64 << 10], leaving[64 << 10];
static size_t used, written;
static KocScrub scrub;
static int began, crashed;

void koc_port_line(const char *line)
{
    char clean[1100];
    size_t size;
    pthread_mutex_lock(&lock);
    if (began && koc_scrub(&scrub, line, clean, sizeof(clean) - 1)) {
        size = strlen(clean); clean[size++] = '\n';
        if (used + size <= sizeof(waiting)) { memcpy(waiting + used, clean, size); used += size; }
    }
    crashed |= scrub.crashed;
    pthread_mutex_unlock(&lock);
}

static void flush(void)
{
    size_t size, at = 0; int file;
    pthread_mutex_lock(&file_lock);
    pthread_mutex_lock(&lock);
    memcpy(leaving, waiting, size = used); used = 0;
    pthread_mutex_unlock(&lock);
    if (size && written + size <= REPORT_CAP && (file = open(REPORT, O_WRONLY | O_CREAT | O_APPEND, 0600)) >= 0) {
        while (at < size) { ssize_t n = write(file, leaving + at, size - at); if (n <= 0) break; at += (size_t)n; }
        written += at; (void)close(file);
    }
    pthread_mutex_unlock(&file_lock);
}

static void *writer(void *unused) { (void)unused; for (;;) { flush(); usleep(1000000); } return NULL; }

static bool wanted(void) { return atomic_load(&logs_on) != 0; }

/* Out of the graphics driver's memory, which may be slow to read any other way. */
__attribute__((target("sse4.1"))) static void copy_out(uint32_t *to, const uint32_t *from, size_t pixels)
{
    for (size_t i = 0; i < pixels; i += 4) _mm_store_si128((__m128i *)(void *)(to + i), _mm_stream_load_si128((__m128i *)(uintptr_t)(from + i)));
}

/* Hands the kit a picture of the game when it wants one, for a screenshot or the live view. The layer lets the graphics
 * chip make it; reading and shrinking happen here, so the game's own threads never wait. */
static void *pictures(void *unused)
{
    static _Alignas(64) uint32_t picture[KOC_SHOT_WIDTH * KOC_SHOT_HEIGHT];
    Ps5kitThumbnail *const thumb = &ps5kit_thumbnail;
    uint32_t number = 0, idle = 0;
    (void)unused;
    for (;;) {
        uint32_t width, height;
        const uint32_t *from;
        if (!__atomic_load_n(&thumb->requested, __ATOMIC_ACQUIRE) || __atomic_load_n(&thumb->ready, __ATOMIC_ACQUIRE)) {
            usleep(idle < 500 ? 2000 : 50000); if (idle < 500) idle++;
            continue;
        }
        idle = 0;
        if (__atomic_load_n(&overlay.shot_done, __ATOMIC_ACQUIRE) == number) __atomic_store_n(&overlay.shot_want, ++number, __ATOMIC_RELEASE);
        while (__atomic_load_n(&overlay.shot_done, __ATOMIC_ACQUIRE) != number && __atomic_load_n(&thumb->requested, __ATOMIC_ACQUIRE)) usleep(1000);
        if (__atomic_load_n(&overlay.shot_done, __ATOMIC_ACQUIRE) != number) continue;    /* no frame came: the kit gave up */
        width = overlay.shot_width; height = overlay.shot_height;
        __atomic_store_n(&overlay.shot_reading, 1, __ATOMIC_SEQ_CST);
        from = (const uint32_t *)(uintptr_t)__atomic_load_n(&overlay.shot_pixels, __ATOMIC_SEQ_CST);
        if (!from || !width || !height || width > KOC_SHOT_WIDTH || height > KOC_SHOT_HEIGHT) from = NULL;
        else copy_out(picture, from, (size_t)width * height);
        __atomic_store_n(&overlay.shot_reading, 0, __ATOMIC_SEQ_CST);
        if (!from) { usleep(1000000); continue; }
        if (__atomic_load_n(&thumb->want_raw, __ATOMIC_ACQUIRE)) {
            thumb->raw = (const unsigned char *)picture; thumb->raw_w = width; thumb->raw_h = height; thumb->raw_bgra = 1;
        } else {
            uint32_t w = PS5KIT_THUMB_MAX_W, h = w * height / width;
            if (h > PS5KIT_THUMB_MAX_H) { h = PS5KIT_THUMB_MAX_H; w = h * width / height; }
            if (w > width || h > height) { w = width; h = height; }
            for (uint32_t y = 0; y < h; y++)
                for (uint32_t x = 0; x < w; x++) {
                    const uint32_t x0 = x * width / w, x1 = (x + 1) * width / w, y0 = y * height / h, y1 = (y + 1) * height / h, n = (x1 - x0) * (y1 - y0);
                    uint32_t r = 0, g = 0, b = 0;
                    unsigned char *out = thumb->rgb + ((size_t)y * w + x) * 3;
                    for (uint32_t v = y0; v < y1; v++)
                        for (uint32_t u = x0; u < x1; u++) { const uint32_t p = picture[v * width + u]; r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; }
                    out[0] = (unsigned char)(r / n); out[1] = (unsigned char)(g / n); out[2] = (unsigned char)(b / n);
                }
            thumb->width = w; thumb->height = h;
        }
        if (__atomic_load_n(&thumb->requested, __ATOMIC_ACQUIRE)) __atomic_store_n(&thumb->ready, 1, __ATOMIC_RELEASE);
    }
    return NULL;
}

static void detail(char *out, size_t size)
{
    snprintf(out, size, "%u fps, %ux%u", (unsigned)overlay.fps, (unsigned)overlay.screen_width, (unsigned)overlay.screen_height);
}

void koc_port_start_screen(const char *from) { load(from, 0); }

void koc_port_begin(const char *from)
{
    static KocAccount account;
    static KocChoices choices;
    char address[24];
    pthread_t thread;

    load(from, 1);
    introduced = !access(SEEN, F_OK);
    if (panel) {
        snprintf(address, sizeof(address), "%llx", (unsigned long long)(uintptr_t)&overlay);
        (void)setenv("PW_KOC_OVERLAY", address, 1);
    }
    /* PlayStation button icons. The game picks its icons by the kind of controller SDL reports, and Wine presents the
     * DualSense as an Xbox one. This is SDL's own switch for the kind; the buttons themselves stay as they are. SDL calls
     * an XInput controller 045e:02fd when Windows' list of devices doesn't tell; the others are what Wine and newer SDLs say. */
    (void)setenv("SDL_GAMECONTROLLERTYPE", "0x045e/0x02fd=PS5,0x045e/0x028e=PS5,0x045e/0x02a1=PS5", 1);
    /* The names this player goes by never go into a report. */
    if (!koc_account_load(from, &account)) koc_scrub_name(&scrub, account.name);
    if (!koc_choices_load(from, &choices)) koc_scrub_name(&scrub, choices.player);
    memset(&account, 0, sizeof(account)); memset(&choices, 0, sizeof(choices));
    (void)unlink(REPORT);
    ps5kit_telemetry_configure(&(Ps5kitTelemetryConfig){ .project = "knockout-city-ps5", .version = KOC_VERSION, .data_dir = DATA,
                                                          .enabled = wanted, .detail = detail });
    ps5kit_telemetry_set_log(REPORT);
    ps5kit_telemetry_set_gpu("PS5", 0, 0);
    pthread_mutex_lock(&lock); began = 1; pthread_mutex_unlock(&lock);
    if (!pthread_create(&thread, NULL, writer, NULL)) pthread_detach(thread);
    if (!pthread_create(&thread, NULL, pictures, NULL)) pthread_detach(thread);
}

void koc_port_end(int expected)
{
    if (!began) return;
    flush();
    if (atomic_load(&logs_on)) ps5kit_telemetry_final(expected || !crashed);
}
