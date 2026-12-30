/* The start screen without a console: presses buttons, plays the service, checks where it ends up, keeps pictures. */
#include "../koc_net.h"
#include "../koc_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static KocUi ui; static uint32_t *px, *sky; static uint64_t now = 1000; static int bad, answer_code; static const char *answer_text; static char asked[1600], folder[200]; static const char *out;
int koc_net_detail(void) { return 0; }
int koc_net_request(const char *host, const char *path, const char *body, char *o, size_t n) { (void)host; snprintf(asked, sizeof(asked), "%s %s", path, body ? body : ""); snprintf(o, n, "%s", answer_text ? answer_text : ""); return answer_code; }
static void check(const char *name, int ok) { bad += !ok; printf("%s %s\n", ok ? "ok  " : "FAIL", name); }
static void press(uint32_t b) { koc_ui_pad(&ui, b, now += 20); koc_ui_pad(&ui, 0, now += 20); }
static void service(int code, const char *text) { answer_code = code; answer_text = text; KocRequest *r = koc_ui_request(&ui); asked[0] = 0; if (r) { koc_ui_run(r); koc_ui_answer(&ui); } }
static void picture(const char *name) { char p[300]; FILE *f; koc_ui_draw(&ui, px, sky); snprintf(p, sizeof(p), "%s/%s.raw", out, name); f = fopen(p, "wb"); fwrite(px, 4, KOC_WIDTH * KOC_HEIGHT, f); fclose(f); }
static void type(const char *text) { koc_ui_typed(&ui, text); }
static int has(const char *file) { char p[300]; snprintf(p, sizeof(p), "%s/%s", folder, file); return !access(p, F_OK); }
#define LIST "[{\"name\":\"RAVE\",\"ip\":\"203.0.113.9:23600\",\"region\":\"EU\",\"status\":\"online\",\"players\":0,\"maxPlayers\":24},{\"name\":\"KOCam\",\"ip\":\"203.0.113.8:23600\",\"region\":\"EU\",\"status\":\"offline\",\"players\":0,\"maxPlayers\":24},{\"name\":\"TCNS\",\"ip\":\"203.0.113.7:23600\",\"region\":\"NA\",\"status\":\"online\",\"players\":11,\"maxPlayers\":100}]"
#define ARGS "-username=Player1 -backend=172.30.0.106:23600 -lang=en -log_level=info"
int main(int argc, char **argv)
{
    char many[6000] = "[", one[300]; struct stat st;
    if (argc < 2) return 2;
    out = argv[1]; snprintf(folder, sizeof(folder), "%s/data", out); mkdir(folder, 0700); px = malloc(KOC_WIDTH * KOC_HEIGHT * 4); sky = malloc(KOC_WIDTH * KOC_HEIGHT * 4);
    char wipe[260]; snprintf(wipe, sizeof(wipe), "rm -f '%s'/*", folder); if (system(wipe)) return 2;

    koc_ui_open(&ui, folder, ARGS); check("first launch asks to sign in", ui.screen == KOC_SCREEN_SIGN_IN && !ui.waiting); picture("1-sign-in");
    koc_ui_pad(&ui, 0, now += 20); check("meanwhile the list is fetched", ui.waiting && ui.quiet); service(KOC_NET_NAME, NULL); check("no internet shows before scanning", ui.bad && ui.offline); koc_ui_pad(&ui, 0, now += 31000); service(200, LIST); check("and goes away by itself", !ui.note[0] && ui.loaded && ui.screen == KOC_SCREEN_SIGN_IN); picture("1-sign-in");
    press(KOC_CROSS); check("nothing is sent without a code", !koc_ui_request(&ui) && ui.bad); picture("2-no-code");
    press(KOC_UP); check("up starts at 0", ui.digits[0] == '0'); press(KOC_DOWN); check("down from 0 is 9", ui.digits[0] == '9');
    koc_ui_pad(&ui, KOC_DOWN, now += 20); for (int i = 0; i < 30; i++) koc_ui_pad(&ui, KOC_DOWN, now += 20); koc_ui_pad(&ui, 0, now += 20);
    check("holding down keeps going", ui.digits[0] < '7'); 
    for (int i = 0; i < 6; i++) { while (ui.digits[i] != '1' + i) press(KOC_UP); if (i < 5) press(KOC_CROSS); } check("cross steps to the next box", ui.cell == 5); picture("3-code");
    press(KOC_CIRCLE); check("circle erases", !ui.digits[5]); press(KOC_CIRCLE); check("and steps back", ui.cell == 4 && !ui.digits[4]); while (ui.digits[4] != '5') press(KOC_UP); press(KOC_CROSS); while (ui.digits[5] != '6') press(KOC_UP);
    press(KOC_CROSS); koc_ui_pad(&ui, 0, now += 200); picture("4-signing-in"); press(KOC_LEFT); check("buttons wait while it signs in", ui.cell == 5);
    service(400, "{\"type\":\"invalid\",\"message\":\"x\"}"); check("the code is what was entered", strstr(asked, "\"123456\"") && ui.screen == KOC_SCREEN_SIGN_IN && ui.bad && !ui.digits[0]); picture("5-wrong-code");
    press(KOC_TRIANGLE); check("triangle opens the keyboard", koc_ui_keyboard(&ui) != NULL); type("12 34"); check("too short a code", ui.bad && !ui.waiting);
    press(KOC_TRIANGLE); type(NULL); check("closing the keyboard changes nothing", !ui.waiting); press(KOC_TRIANGLE); type("123 456"); check("a typed code signs in at once", ui.waiting);
    service(KOC_NET_NAME, NULL); check("no internet keeps the code", ui.bad && ui.digits[0] == '1' && ui.screen == KOC_SCREEN_SIGN_IN); picture("6-no-internet");
    press(KOC_CROSS); service(400, "{\"type\":\"no_account_found\"}"); check("a new account picks a name", ui.screen == KOC_SCREEN_NAME); picture("7-name");
    press(KOC_CROSS); type("a b!"); check("an odd name is refused here", ui.bad && !ui.name[0]); press(KOC_CROSS); type("City_Kid"); check("the name waits for a yes", !ui.waiting && !strcmp(ui.name, "City_Kid")); picture("8-name-typed");
    press(KOC_CROSS); service(400, "{\"type\":\"taken\",\"message\":\"Username already taken\"}"); check("a taken name says so", ui.screen == KOC_SCREEN_NAME && strstr(ui.note, "taken")); 
    press(KOC_CROSS); type("City_Kid2"); press(KOC_CROSS); service(200, "{\"username\":\"City_Kid2\",\"authToken\":\"to\\\"ken\"}"); check("registered with the same code", strstr(asked, "\"City_Kid2\"") && strstr(asked, "123456") && ui.screen == KOC_SCREEN_SERVERS);
    snprintf(one, sizeof(one), "%s/koc-account.json", folder); check("the login is kept, for its owner only", !stat(one, &st) && (st.st_mode & 0777) == 0600);
    koc_ui_pad(&ui, 0, now += 20); check("the list is there at once", ui.count == 3 && ui.quiet); service(200, LIST); check("fullest server first, offline last", !strcmp(ui.servers[0].name, "TCNS") && !strcmp(ui.servers[2].name, "KOCam") && ui.row == 0); picture("10-servers");
    press(KOC_DOWN); press(KOC_DOWN); press(KOC_CROSS); check("an offline server isn't joined", !ui.waiting && ui.bad); 
    koc_ui_pad(&ui, 0, now += 31000); check("the list renews by itself, quietly", ui.waiting && ui.quiet); press(KOC_UP); check("and the buttons keep working", ui.row == 1); service(200, LIST); check("the highlight stays on its server", !strcmp(ui.servers[ui.row].name, "RAVE"));
    press(KOC_CROSS); check("joining while nothing else runs", ui.waiting && ui.request.ask == KOC_ASK_KEY); service(200, "{\"authkey\":\"KEY.1\"}"); check("the key is asked for that server", strstr(asked, "203.0.113.9:23600") && strstr(asked, "to\\\"ken"));
    check("the game's start options", !strcmp(ui.start, "-username=KEY.1 -backend=203.0.113.9:23600 -lang=en -log_level=info")); picture("11-starting");

    koc_ui_open(&ui, folder, ARGS); check("next time: straight to the servers", ui.screen == KOC_SCREEN_SERVERS && !strcmp(ui.account.token, "to\"ken")); koc_ui_pad(&ui, 0, now += 20); service(200, LIST); check("on the one last joined", !strcmp(ui.servers[ui.row].name, "RAVE"));
    koc_ui_pad(&ui, 0, now += 31000); { KocRequest *r = koc_ui_request(&ui), was; check("a renewal is running", r && r->ask == KOC_ASK_SERVERS); memcpy(&was, r, sizeof(was)); press(KOC_CROSS); check("joining meanwhile leaves the other thread's request alone", !memcmp(&was, r, sizeof(was)) && !koc_ui_request(&ui) && ui.queued == KOC_ASK_KEY); picture("9-joining"); press(KOC_DOWN); answer_code = KOC_NET_TIMEOUT; koc_ui_run(r); koc_ui_answer(&ui); }
    check("then it is its turn", ui.waiting == 1 && !ui.bad && ui.request.ask == KOC_ASK_KEY && !ui.queued); service(200, "{\"authkey\":\"K123\"}"); check("and it joins the server that was picked", strstr(asked, "203.0.113.9:23600") && !strncmp(ui.start, "-username=K123 ", 15));
    koc_ui_not_kept(&ui); check("a start that couldn't be handed over", !ui.start[0] && ui.bad);
    koc_ui_open(&ui, folder, ARGS); koc_ui_pad(&ui, 0, now += 20); service(200, LIST); press(KOC_CROSS); service(401, "{}"); check("an ended login asks again", ui.screen == KOC_SCREEN_SIGN_IN && ui.bad && !has("koc-account.json")); picture("12-ended");

    press(KOC_SQUARE); check("private server without an account", ui.screen == KOC_SCREEN_PRIVATE && !strcmp(ui.choices.address, "172.30.0.106:23600")); picture("13-private");
    press(KOC_SQUARE); type("nonsense address!"); check("an odd address is refused", ui.bad); press(KOC_SQUARE); type("192.168.1.20"); check("the usual port is added", !strcmp(ui.choices.address, "192.168.1.20:23600")); press(KOC_TRIANGLE); type("Me_2"); press(KOC_CROSS);
    check("private start options", !strcmp(ui.start, "-username=Me_2 -backend=192.168.1.20:23600 -lang=en -log_level=info")); koc_ui_open(&ui, folder, ARGS); check("and they are remembered", !strcmp(ui.choices.address, "192.168.1.20:23600") && !strcmp(ui.choices.player, "Me_2"));
    koc_ui_open(&ui, "/nonexistent", "-backend=x"); press(KOC_SQUARE); check("no address yet", !ui.choices.address[0]); press(KOC_CROSS); check("so cross asks for it", ui.typing == KOC_TYPE_ADDRESS); type(NULL); press(KOC_CIRCLE);
    if (ui.waiting) service(200, LIST);
    press(KOC_TRIANGLE); type("123456"); service(200, "{\"username\":\"A\",\"authToken\":\"b\"}"); check("a full disk doesn't stop you", ui.screen == KOC_SCREEN_SERVERS && ui.bad);
    koc_ui_open(&ui, folder, ARGS); press(KOC_TRIANGLE); type("123456"); service(200, "{\"username\":\"City_Kid2\",\"authToken\":\"b\"}"); koc_ui_pad(&ui, 0, now += 20);
    for (int i = 0; i < 40; i++) { snprintf(one, sizeof(one), "%s{\"name\":\"Server %d with a rather long name\",\"ip\":\"10.0.0.%d:23600\",\"status\":\"online\",\"region\":\"Caf\\u00e9\",\"players\":%d,\"maxPlayers\":100}", i ? "," : "", i, i + 1, i); strcat(many, one); } strcat(many, "]");
    service(200, many); check("no more than fit", ui.count == KOC_SERVERS_MAX); for (int i = 0; i < 20; i++) press(KOC_DOWN); picture("14-many"); for (int i = 0; i < 40; i++) press(KOC_DOWN); check("the private server is last", ui.row == ui.count); picture("15-end");
    press(KOC_TRIANGLE); picture("16-sign-out"); press(KOC_CIRCLE); check("circle keeps you signed in", ui.screen == KOC_SCREEN_SERVERS && has("koc-account.json")); press(KOC_TRIANGLE); press(KOC_CROSS); check("signing out removes the login", ui.screen == KOC_SCREEN_SIGN_IN && !has("koc-account.json"));
    srand(3); for (int i = 0; i < 60000; i++) { press(1u << (rand() % 16)); if (ui.typing) type(rand() % 3 ? "123456" : "\xc3\xa9\xff"); if (rand() % 3 == 0) service(rand() % 2 ? 200 : rand() % 2 ? 401 : KOC_NET_TIMEOUT, rand() % 2 ? LIST : "{\"username\":\"A\",\"authToken\":\"b\",\"authkey\":\"key\"}"); if (ui.start[0] || i % 5000 == 0) { koc_ui_draw(&ui, px, sky); koc_ui_open(&ui, folder, ARGS); } }
    check("60,000 random presses", 1);
    printf("failures: %d\n", bad); return bad != 0;
}
