/* The settings menu without a console: opens it, uses it, and writes what it draws (raw B,G,R,X) for menu.sh. */
#include "../koc_overlay.h"
#include "../koc_port.h"
#include "koc_api.h"
#include "ps5kit/telemetry.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
char ps5kit_update_latest[24] = "1.0.1", ps5kit_update_notes[2600] = "- Made-up notes for this picture\n- A second line";
volatile unsigned ps5kit_update_state = PS5KIT_UPDATE_CURRENT, ps5kit_update_seq;
Ps5kitThumbnail ps5kit_thumbnail;
volatile uint64_t ps5kit_telemetry_frames; volatile double ps5kit_telemetry_fps;
static Ps5kitTelemetryConfig used; static int notice;
void ps5kit_telemetry_check_update(void) {}
void ps5kit_telemetry_configure(const Ps5kitTelemetryConfig *c) { used = *c; }
void ps5kit_telemetry_set_log(const char *p) { (void)p; }
void ps5kit_telemetry_set_gpu(const char *n, uint32_t a, uint32_t b) { (void)n; (void)a; (void)b; }
void ps5kit_telemetry_frame(void) { ps5kit_telemetry_frames++; }
void ps5kit_telemetry_final(int c) { (void)c; }
bool ps5kit_notice_take(char *o, size_t n) { if (!notice) return false; notice = 0; snprintf(o, n, "A made-up message from the server"); return true; }
int koc_account_load(const char *f, KocAccount *a) { (void)f; (void)a; return -1; }
int koc_choices_load(const char *f, KocChoices *c) { (void)f; (void)c; return -1; }
static uint64_t now = 1000; static KocOverlay *o; static const char *out;
static int tick(uint32_t held, int ms) { const KocPortPad p = { held, 128, 128 }; int r = 0; for (; ms > 0; ms -= 16) { o->frames++; r = koc_port_tick(&p, now += 16); } return r; }
static void press(uint32_t b) { assert(tick(b, 16) == 1); tick(0, 32); }
static void save(const char *name)
{
    char p[300]; snprintf(p, sizeof(p), "%s/%s-%ux%u.raw", out, name, o->width, o->height);
    FILE *f = fopen(p, "wb"); fwrite((void *)(uintptr_t)o->pixels, 4, (size_t)o->width * o->height, f); fclose(f);
}
int main(int argc, char **argv)
{
    char file[300];
    assert(argc > 1); out = argv[1];
    koc_port_begin(out); o = (KocOverlay *)(uintptr_t)strtoull(getenv("PW_KOC_OVERLAY"), NULL, 16);
    assert(o->magic == KOC_OVERLAY_MAGIC && o->show_fps == 1 && used.enabled() && !used.live_allowed);
    o->screen_width = 1920; o->screen_height = 1080; o->fps = 118;
    char line[160]; used.detail(line, sizeof(line)); assert(!strcmp(line, "118 fps, 1920x1080"));
    assert(!tick(0, 100) && !tick(0x100000, 2000) && !o->show);         /* holding the touch pad does nothing */
    assert(!tick(0x2, 1000) && !tick(0x4, 1000) && !tick(0x6, 300) && !tick(0, 50) && !o->show);
    tick(0, 9000); if (o->show) { assert(o->show == 2); save("hint"); tick(0, 9000); } assert(!o->show);
    notice = 1; tick(0, 1100); assert(o->show == 2); save("notice"); tick(0, 9000); assert(!o->show);
    assert(tick(0x6, 600) == 1 && o->show == 1 && !(o->sequence & 1)); assert(tick(0, 32) == 1); save("menu");
    press(0x20); press(0x40); press(0x40); press(0x40); press(0x20); press(0x40); press(0x20); save("changed");
    assert(o->show_fps == 1); press(0x40); press(0x40); press(0x4000); save("updates"); press(0x2000);
    assert(tick(0x2000, 16) == 1 && !o->show && !o->show_fps && !used.enabled()); assert(tick(0x2000, 100) == 1 && tick(0, 16) == 0 && !tick(0x2000, 16));
    assert(koc_port_picture_take(out) == 0 && koc_port_picture_take(out) == -1 && !koc_port_again());
    o->screen_width = 3840; o->screen_height = 2160; tick(0, 32); tick(0x6, 600); tick(0, 32); assert(o->height * 2 < 2160); press(0x40); assert(tick(0x4000, 16) == 1);
    assert(koc_port_again() == KOC_AGAIN_SERVER && !o->show);
    snprintf(file, sizeof(file), "%s/koc-picture", out); (void)unlink(file);
    puts("menu: all good"); return 0;
}
