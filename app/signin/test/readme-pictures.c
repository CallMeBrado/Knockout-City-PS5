/* Draws the start screen's pictures for the README, with made-up players, addresses and numbers. No network, no game. */
#include "../koc_net.h"
#include "../koc_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static KocUi ui; static uint32_t *px, *sky; static uint64_t now = 1000; static const char *out;
static const char LIST[] = "[{\"name\":\"RAVE\",\"ip\":\"203.0.113.9:23600\",\"region\":\"EU\",\"status\":\"online\",\"players\":6,\"maxPlayers\":24},"
    "{\"name\":\"KOCam\",\"ip\":\"203.0.113.8:23600\",\"region\":\"EU\",\"status\":\"offline\",\"players\":0,\"maxPlayers\":24},"
    "{\"name\":\"TCNS\",\"ip\":\"203.0.113.7:23600\",\"region\":\"NA\",\"status\":\"online\",\"players\":42,\"maxPlayers\":100}]";
int koc_net_detail(void) { return 0; }
int koc_net_request(const char *host, const char *path, const char *body, char *o, size_t n) { (void)host; (void)path; (void)body; snprintf(o, n, "%s", LIST); return 200; }
static void press(uint32_t b) { koc_ui_pad(&ui, b, now += 20); koc_ui_pad(&ui, 0, now += 20); }
static void picture(const char *name)
{
    char p[300]; FILE *f;
    koc_ui_draw(&ui, px, sky); snprintf(p, sizeof(p), "%s/%s.raw", out, name);
    if ((f = fopen(p, "wb"))) { fwrite(px, 4, KOC_WIDTH * KOC_HEIGHT, f); fclose(f); }
}
int main(int argc, char **argv)
{
    KocDrive d[2] = { { "M.2 drive", "/mnt/ext1", 812000000000ull, 0 }, { "the PS5's own storage", "/data", 94000000000ull, 0 } };
    KocSteam s; KocRequest *r; char folder[260];
    if (argc < 2) return 2;
    out = argv[1]; snprintf(folder, sizeof(folder), "%s/data", out); mkdir(folder, 0700);
    px = malloc((size_t)KOC_WIDTH * KOC_HEIGHT * 4); sky = malloc((size_t)KOC_WIDTH * KOC_HEIGHT * 4);
    koc_ui_open(&ui, folder, ""); koc_ui_need_game(&ui); koc_ui_drives(&ui, d, 2); picture("get-the-game");
    press(KOC_CROSS); picture("pick-a-drive"); press(KOC_CROSS);
    memset(&s, 0, sizeof(s)); s.phase = KOC_STEAM_LOADING; strcpy(s.file, "data-shared.zip"); s.part = 2; s.parts = 3; s.received = 8123456789ull; s.total = KOC_GAME_SIZE; s.rate = 69000000;
    now += 1000; koc_ui_pad(&ui, 0, now); koc_ui_steam(&ui, &s); picture("download");
    now += 1000; koc_ui_pad(&ui, 0, now); s.phase = KOC_STEAM_DONE; koc_ui_steam(&ui, &s); picture("picture-choice");
    press(KOC_CROSS); ui.note[0] = 0; picture("sign-in");
    snprintf(ui.account.name, sizeof(ui.account.name), "City_Kid"); snprintf(ui.account.token, sizeof(ui.account.token), "none");
    ui.screen = KOC_SCREEN_SERVERS; ui.note[0] = 0; ui.renew_at = 0; ui.waiting = 0;
    koc_ui_pad(&ui, 0, now += 20); if ((r = koc_ui_request(&ui))) { koc_ui_run(r); koc_ui_answer(&ui); } picture("servers");
    return 0;
}
