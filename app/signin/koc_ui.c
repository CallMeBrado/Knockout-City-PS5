#include "koc_ui.h"
#include "koc_font.h"
#include "koc_net.h"
#include "koc_picture.h"
#include "koc_qr.h"
#include "koc_qr_make.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ROWS = 6, FIRST_REPEAT_MS = 380, REPEAT_MS = 90, RENEW_MS = 30000 };

/* ---- what the buttons do --------------------------------------------------------------------- */

/* The text, or as much of it as there is room for. */
static void keep(char *to, size_t size, const char *text) { size_t n = strlen(text); if (n >= size) n = size - 1; memcpy(to, text, n); to[n] = 0; }

static void note(KocUi *ui, int bad, const char *text) { snprintf(ui->note, sizeof(ui->note), "%s", text); ui->bad = bad; ui->dirty = 1; }

static void go(KocUi *ui, KocScreen screen)
{
    ui->screen = screen; ui->note[0] = 0; ui->bad = 0; ui->dirty = 1;
    if (screen == KOC_SCREEN_SIGN_IN) { memset(ui->digits, 0, sizeof(ui->digits)); ui->cell = 0; }
    if (screen == KOC_SCREEN_SERVERS) ui->renew_at = 0;
}

/* Before the game first starts, and from the list of servers. */
static void picked_picture(KocUi *ui)
{
    const int bad = koc_picture_set(ui->folder, (KocPicture)ui->picture);
    go(ui, ui->account.name[0] ? KOC_SCREEN_SERVERS : KOC_SCREEN_SIGN_IN);
    note(ui, bad, bad ? "Your picture choice couldn't be saved. You can set it in the game's video settings." : "Saved. You can change it any time in the game's video settings.");
}

/* ---- getting the game */

/* 23.5 GB, 812 GB, 640 MB. */
static const char *amount(char text[16], uint64_t bytes)
{
    unsigned tenths = (unsigned)((bytes + 50000000u) / 100000000u);
    if (tenths < 10) snprintf(text, 16, "%u MB", (unsigned)(bytes / 1000000u));
    else if (tenths < 1000) snprintf(text, 16, "%u.%u GB", tenths / 10, tenths % 10);
    else snprintf(text, 16, "%u GB", tenths / 10 % 1000000u);
    return text;
}

void koc_ui_need_game(KocUi *ui) { go(ui, KOC_SCREEN_GET); }

void koc_ui_drives(KocUi *ui, const KocDrive *drives, int count)
{
    char at[16] = "";
    if (count > KOC_DRIVES_MAX) count = KOC_DRIVES_MAX;
    if (ui->drive < ui->drive_count) memcpy(at, ui->drives[ui->drive].mount, sizeof(at));
    if (count != ui->drive_count) ui->dirty = 1;
    for (int i = 0; i < count && i < ui->drive_count; i++)
        if (strcmp(drives[i].mount, ui->drives[i].mount) || drives[i].free / 100000000u != ui->drives[i].free / 100000000u || drives[i].here != ui->drives[i].here) ui->dirty = 1;
    memcpy(ui->drives, drives, (size_t)count * sizeof(*drives)); ui->drive_count = count; ui->drive = 0;
    for (int i = 0; i < count; i++) if (!strcmp(drives[i].mount, at)) ui->drive = i;
}

KocGetting koc_ui_getting(const KocUi *ui, KocDrive *drive)
{
    if (ui->screen == KOC_SCREEN_GET || ui->screen == KOC_SCREEN_DRIVE) return KOC_GET_DRIVES;
    if ((ui->screen != KOC_SCREEN_IMPORT && ui->screen != KOC_SCREEN_STEAM) || ui->drive >= ui->drive_count) return KOC_GET_NOTHING;
    *drive = ui->drives[ui->drive];
    return ui->screen == KOC_SCREEN_IMPORT ? KOC_GET_IMPORT : KOC_GET_STEAM;
}

/* On to the import or the download, onto the highlighted drive. */
static void get(KocUi *ui)
{
    const KocDrive *d = &ui->drives[ui->drive];
    char line[160], free[16], need[16];
    if (!koc_game_fits(d)) {
        snprintf(line, sizeof(line), "There isn't enough room on %s%s. It has %s free, and the game needs %s.", strncmp(d->name, "the ", 4) ? "the " : "", d->name,
                 amount(free, d->free), amount(need, KOC_GAME_SIZE - (d->here < KOC_GAME_SIZE ? d->here : 0)));
        note(ui, 1, line); return;
    }
    memset(&ui->import, 0, sizeof(ui->import)); memset(&ui->steam, 0, sizeof(ui->steam));
    go(ui, ui->by_hand ? KOC_SCREEN_IMPORT : KOC_SCREEN_STEAM);
}

static void picked_way(KocUi *ui)
{
    if (!ui->drive_count) { note(ui, 1, "The PS5's drives can't be read. Close the app and open it again."); return; }
    /* First the one it was begun on, else the first with room. */
    ui->drive = 0;
    for (int i = ui->drive_count - 1; i >= 0; i--) if (koc_game_fits(&ui->drives[i])) ui->drive = i;
    for (int i = ui->drive_count - 1; i >= 0; i--) if (koc_game_fits(&ui->drives[i]) && ui->drives[i].here) ui->drive = i;
    if (ui->drive_count > 1) go(ui, KOC_SCREEN_DRIVE); else get(ui);
}

/* Back from the import or the download. While files are coming in, only on the second press. */
static void leave_get(KocUi *ui, int moving, int sure)
{
    if (moving && !sure) { ui->sure = 1; note(ui, 1, "The game is still coming in. Press Circle again to stop. You can go on from there later."); return; }
    go(ui, ui->drive_count > 1 ? KOC_SCREEN_DRIVE : KOC_SCREEN_GET);
}

static void have_game(KocUi *ui)
{
    if (!koc_picture_there(ui->folder)) { ui->picture_later = 0; go(ui, KOC_SCREEN_PICTURE); note(ui, 0, "The game is on your PS5."); return; }
    go(ui, ui->account.name[0] ? KOC_SCREEN_SERVERS : KOC_SCREEN_SIGN_IN);
    note(ui, 0, ui->account.name[0] ? "The game is on your PS5." : "The game is on your PS5. Sign in to play online.");
}

/* Often enough to see it move; every picture takes a moment to draw. */
static int due(const KocUi *ui) { return ui->now - ui->shown_at >= 400; }

void koc_ui_import(KocUi *ui, const KocImport *now)
{
    KocImport *was = &ui->import;
    if (ui->screen != KOC_SCREEN_IMPORT) return;
    if (now->complete) { have_game(ui); return; }
    if (ui->sure && !now->active) { ui->sure = 0; ui->note[0] = 0; }
    if (strcmp(now->host, was->host) || now->port != was->port || now->active != was->active || strcmp(now->message, was->message) || (memcmp(now, was, sizeof(*now)) && due(ui))) {
        *was = *now; ui->dirty = 1; ui->shown_at = ui->now;
    }
}

void koc_ui_steam(KocUi *ui, const KocSteam *now)
{
    KocSteam *was = &ui->steam;
    if (ui->screen != KOC_SCREEN_STEAM) return;
    if (now->phase == KOC_STEAM_DONE) { have_game(ui); return; }
    if (ui->sure && now->phase != KOC_STEAM_LOADING) { ui->sure = 0; ui->note[0] = 0; }
    if (now->phase != was->phase || strcmp(now->link, was->link) || strcmp(now->message, was->message) || (memcmp(now, was, sizeof(*now)) && due(ui))) { *was = *now; ui->dirty = 1; ui->shown_at = ui->now; }
}

static void ask(KocUi *ui, KocAsk what)
{
    KocRequest *r = &ui->request;
    if (ui->waiting == 2) {         /* another thread has the request: this one is next */
        ui->quiet = 0; ui->note[0] = 0; ui->bad = 0; ui->dirty = 1;
        if (what != KOC_ASK_SERVERS) ui->queued = what;
        return;
    }
    memset(r, 0, sizeof(*r)); r->ask = what;
    for (int i = 0; i < 6; i++) r->code[i] = ui->digits[i];
    snprintf(r->name, sizeof(r->name), "%s", ui->name);
    snprintf(r->address, sizeof(r->address), "%s", ui->join);
    r->account = ui->account;
    ui->waiting = 1; ui->quiet = what == KOC_ASK_SERVERS && (ui->loaded || ui->screen == KOC_SCREEN_SIGN_IN); ui->dirty = 1;
    if (!ui->quiet) { ui->note[0] = 0; ui->bad = 0; }
}

/* A value of the app's own start options, such as -backend=ADDRESS. */
static void option(const char *args, const char *name, char *out, size_t size)
{
    const char *at = args ? strstr(args, name) : NULL;
    size_t n = 0;
    if (!at) return;
    at += strlen(name);
    while (at[n] && at[n] != ' ' && n + 1 < size) { out[n] = at[n]; n++; }
    out[n] = 0;
}

void koc_ui_open(KocUi *ui, const char *folder, const char *args)
{
    memset(ui, 0, sizeof(*ui));
    ui->folder = folder; ui->dirty = 1;
    option(args, "-backend=", ui->choices.address, sizeof(ui->choices.address));
    option(args, "-username=", ui->choices.player, sizeof(ui->choices.player));
    if (!koc_plain_address(ui->choices.address)) ui->choices.address[0] = 0;
    if (!koc_plain_name(ui->choices.player, 3, 20)) snprintf(ui->choices.player, sizeof(ui->choices.player), "Player1");
    (void)koc_choices_load(folder, &ui->choices);
    go(ui, koc_account_load(folder, &ui->account) ? KOC_SCREEN_SIGN_IN : KOC_SCREEN_SERVERS);
    if (!koc_picture_there(folder)) go(ui, KOC_SCREEN_PICTURE);
}

void koc_ui_again(KocUi *ui, int private_server)
{
    if (private_server) { go(ui, KOC_SCREEN_PRIVATE); note(ui, 0, "The game was updated. Start it again."); }
    else if (ui->account.name[0]) ui->again = 1;
}

/* Rows of the list: the servers, then the private one. */
static int rows(const KocUi *ui) { return ui->count + 1; }

static void sign_in(KocUi *ui)
{
    for (int i = 0; i < 6; i++) if (!ui->digits[i]) { ui->cell = i; note(ui, 1, "Enter all 6 numbers from your phone first."); return; }
    ask(ui, KOC_ASK_LOGIN);
}

static void finish(KocUi *ui, const char *player, const char *address)
{
    snprintf(ui->start, sizeof(ui->start), "-username=%s -backend=%s -lang=en -log_level=info", player, address);
}

static void pressed(KocUi *ui, uint32_t button)
{
    int sure = ui->sure;
    ui->dirty = 1; ui->note[0] = 0; ui->bad = 0; ui->offline = 0; ui->sure = 0;
    switch (ui->screen) {
    case KOC_SCREEN_GET:
        if (button == KOC_UP) ui->by_hand = 0;
        if (button == KOC_DOWN) ui->by_hand = 1;
        if (button == KOC_CROSS) picked_way(ui);
        break;
    case KOC_SCREEN_DRIVE:
        if (button == KOC_UP && ui->drive) ui->drive--;
        if (button == KOC_DOWN && ui->drive + 1 < ui->drive_count) ui->drive++;
        if (button == KOC_CROSS) get(ui);
        if (button == KOC_CIRCLE) go(ui, KOC_SCREEN_GET);
        break;
    case KOC_SCREEN_IMPORT:
        if (button == KOC_CIRCLE) leave_get(ui, ui->import.active, sure);
        break;
    case KOC_SCREEN_STEAM:
        if (button == KOC_CIRCLE) leave_get(ui, ui->steam.phase == KOC_STEAM_LOADING, sure);
        break;
    case KOC_SCREEN_PICTURE:
        if (button == KOC_UP && ui->picture) ui->picture--;
        if (button == KOC_DOWN && ui->picture + 1 < KOC_PICTURES) ui->picture++;
        if (button == KOC_CROSS) picked_picture(ui);
        if (button == KOC_CIRCLE && ui->picture_later) go(ui, KOC_SCREEN_SERVERS);
        break;
    case KOC_SCREEN_SIGN_IN:
        if (button == KOC_LEFT && ui->cell) ui->cell--;
        if (button == KOC_RIGHT && ui->cell < 5) ui->cell++;
        if (button == KOC_UP || button == KOC_DOWN) {
            char *d = &ui->digits[ui->cell];
            *d = !*d ? (button == KOC_UP ? '0' : '9') : button == KOC_UP ? (*d == '9' ? '0' : *d + 1) : (*d == '0' ? '9' : *d - 1);
        }
        if (button == KOC_CIRCLE) { if (!ui->digits[ui->cell] && ui->cell) ui->cell--; ui->digits[ui->cell] = 0; }
        if (button == KOC_TRIANGLE) ui->typing = KOC_TYPE_CODE;
        if (button == KOC_SQUARE) go(ui, KOC_SCREEN_PRIVATE);
        if (button == KOC_CROSS) {
            /* Cross steps through the boxes, and signs in from the last one. */
            if (ui->digits[ui->cell] && ui->cell < 5 && !ui->digits[ui->cell + 1]) ui->cell++;
            else sign_in(ui);
        }
        break;
    case KOC_SCREEN_NAME:
        if (button == KOC_TRIANGLE || (button == KOC_CROSS && !ui->name[0])) ui->typing = KOC_TYPE_NAME;
        else if (button == KOC_CROSS) ask(ui, KOC_ASK_REGISTER);
        if (button == KOC_CIRCLE) go(ui, KOC_SCREEN_SIGN_IN);
        break;
    case KOC_SCREEN_SERVERS:
        if (button == KOC_UP && ui->row) ui->row--;
        if (button == KOC_DOWN && ui->row + 1 < rows(ui)) ui->row++;
        if (button == KOC_TRIANGLE) go(ui, KOC_SCREEN_SIGN_OUT);
        if (button == KOC_CIRCLE) { ui->picture_later = 1; go(ui, KOC_SCREEN_PICTURE); }
        if (button == KOC_SQUARE) { ask(ui, KOC_ASK_SERVERS); ui->quiet = 0; }
        if (button == KOC_CROSS) {
            if (ui->row == ui->count) go(ui, KOC_SCREEN_PRIVATE);
            else if (!ui->servers[ui->row].online) note(ui, 1, "That server is offline right now. Pick another one.");
            else {
                snprintf(ui->join, sizeof(ui->join), "%s", ui->servers[ui->row].address);
                ask(ui, KOC_ASK_KEY);
                snprintf(ui->choices.server, sizeof(ui->choices.server), "%s", ui->servers[ui->row].name);
            }
        }
        break;
    case KOC_SCREEN_PRIVATE:
        if (button == KOC_SQUARE || (button == KOC_CROSS && !ui->choices.address[0])) ui->typing = KOC_TYPE_ADDRESS;
        else if (button == KOC_CROSS) {
            (void)koc_choices_save(ui->folder, &ui->choices);
            finish(ui, ui->choices.player, ui->choices.address);
        }
        if (button == KOC_TRIANGLE) ui->typing = KOC_TYPE_PLAYER;
        if (button == KOC_CIRCLE) go(ui, ui->account.name[0] ? KOC_SCREEN_SERVERS : KOC_SCREEN_SIGN_IN);
        break;
    case KOC_SCREEN_SIGN_OUT:
        if (button == KOC_CROSS) {
            koc_account_forget(ui->folder); memset(&ui->account, 0, sizeof(ui->account));
            ui->loaded = ui->count = ui->row = ui->first = 0;
            go(ui, KOC_SCREEN_SIGN_IN);
        }
        if (button == KOC_CIRCLE) go(ui, KOC_SCREEN_SERVERS);
        break;
    }
}

void koc_ui_pad(KocUi *ui, uint32_t held, uint64_t now)
{
    static const uint32_t order[] = { KOC_UP, KOC_DOWN, KOC_LEFT, KOC_RIGHT, KOC_CROSS, KOC_CIRCLE, KOC_SQUARE, KOC_TRIANGLE };
    uint32_t fresh = held & ~ui->held, arrows = held & (KOC_UP | KOC_DOWN | KOC_LEFT | KOC_RIGHT);

    ui->now = now; ui->held = held;
    if (ui->waiting && !ui->quiet) {                /* the wheel turns; the buttons wait */
        ui->repeat = 0;
        if ((int)(now / 80 % 12) != ui->frame) { ui->frame = (int)(now / 80 % 12); ui->dirty = 1; }
        return;
    }
    if (ui->typing || ui->start[0]) return;
    if (fresh) ui->again = 0;
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++)
        if (fresh & order[i]) { pressed(ui, order[i]); break; }
    if (fresh & arrows) { ui->repeat = fresh & arrows & -(fresh & arrows); ui->repeat_at = now + FIRST_REPEAT_MS; }
    else if (!(arrows & ui->repeat)) ui->repeat = 0;
    else if (now >= ui->repeat_at) { ui->repeat_at = now + REPEAT_MS; pressed(ui, ui->repeat); }
    /* The sign-in screen fetches it too: it shows at once whether Pirate Radio can be reached. */
    if ((ui->screen == KOC_SCREEN_SERVERS || (ui->screen == KOC_SCREEN_SIGN_IN && !ui->loaded)) && !ui->waiting && !ui->typing && now >= ui->renew_at) ask(ui, KOC_ASK_SERVERS);
}

KocRequest *koc_ui_request(KocUi *ui)
{
    if (ui->waiting != 1) return NULL;
    ui->waiting = 2;
    return &ui->request;
}

void koc_ui_run(KocRequest *r)
{
    switch (r->ask) {
    case KOC_ASK_SERVERS: r->result = koc_api_servers(r->servers, KOC_SERVERS_MAX, &r->count); break;
    case KOC_ASK_LOGIN: r->result = koc_api_login(r->code, &r->account, r->message, sizeof(r->message)); break;
    case KOC_ASK_REGISTER: r->result = koc_api_register(r->name, r->code, &r->account, r->message, sizeof(r->message)); break;
    case KOC_ASK_KEY: r->result = koc_api_key(&r->account, r->address, r->key, sizeof(r->key)); break;
    default: r->result = KOC_STRANGE;
    }
    r->detail = koc_net_detail();
}

static const char *trouble(int result)
{
    switch (result) {
    case KOC_NET_NAME: return "Pirate Radio can't be reached. Is the PS5 connected to the internet?";
    case KOC_NET_CONNECT: return "The connection to Pirate Radio broke off. Try again.";
    case KOC_NET_TIMEOUT: return "Pirate Radio is taking too long to answer. Try again.";
    case KOC_NET_UNTRUSTED: return "That wasn't really Pirate Radio, so nothing was sent. Check the PS5's date and network.";
    case KOC_NET_SETUP: return "The secure connection couldn't start. Close the app and open it again.";
    default: return "Pirate Radio gave an answer this app doesn't know. Try again in a few minutes.";
    }
}

static void signed_in(KocUi *ui, const KocRequest *r)
{
    ui->account = r->account;
    go(ui, KOC_SCREEN_SERVERS);
    if (koc_account_save(ui->folder, &ui->account)) note(ui, 1, "You're signed in, but it couldn't be saved. You'll have to sign in again next time.");
}

void koc_ui_answer(KocUi *ui)
{
    KocRequest *r = &ui->request;
    char line[160];
    int quiet = ui->quiet || ui->queued;
    KocAsk next = ui->queued;

    ui->waiting = ui->quiet = 0; ui->queued = KOC_ASK_NOTHING; ui->dirty = 1;
    switch (r->ask) {
    case KOC_ASK_SERVERS: {
        char at[64] = "";
        ui->renew_at = ui->now + RENEW_MS;
        if (r->result != KOC_OK) {
            if (!quiet || (ui->screen == KOC_SCREEN_SIGN_IN && !next && !ui->note[0])) { note(ui, 1, trouble(r->result)); ui->offline = 1; }
            break;
        }
        if (ui->offline) { ui->offline = 0; ui->note[0] = 0; ui->bad = 0; }
        /* The highlight stays on its server; the first time it goes to the one last joined. */
        if (ui->row < ui->count) snprintf(at, sizeof(at), "%s", ui->servers[ui->row].name);
        else if (!ui->loaded) snprintf(at, sizeof(at), "%s", ui->choices.server);
        int private_row = ui->loaded && ui->row == ui->count;
        memcpy(ui->servers, r->servers, sizeof(ui->servers)); ui->count = r->count;
        /* The fullest first: that is where the games are. */
        for (int i = 1; i < ui->count; i++)
            for (int k = i; k && (ui->servers[k].online > ui->servers[k - 1].online ||
                 (ui->servers[k].online == ui->servers[k - 1].online && ui->servers[k].players > ui->servers[k - 1].players)); k--) {
                KocServer s = ui->servers[k]; ui->servers[k] = ui->servers[k - 1]; ui->servers[k - 1] = s;
            }
        ui->row = private_row ? ui->count : 0;
        for (int i = 0; i < ui->count && !private_row; i++) if (!strcmp(ui->servers[i].name, at)) ui->row = i;
        ui->loaded = 1;
        if (!ui->count) note(ui, 1, "No Pirate Radio servers are on right now.");
        break;
    }
    case KOC_ASK_LOGIN:
        if (r->result == KOC_OK) signed_in(ui, r);
        else if (r->result == KOC_NO_ACCOUNT) { ui->name[0] = 0; go(ui, KOC_SCREEN_NAME); }
        else if (r->result == KOC_REFUSED) { go(ui, KOC_SCREEN_SIGN_IN); note(ui, 1, "That code didn't work. Open the page again for a new one."); }
        else note(ui, 1, trouble(r->result));
        break;
    case KOC_ASK_REGISTER:
        if (r->result == KOC_OK) signed_in(ui, r);
        else if (r->result == KOC_REFUSED) {
            snprintf(line, sizeof(line), "%s", r->message[0] ? r->message : "That name was refused. It may be taken.");
            note(ui, 1, line); ui->name[0] = 0;
        } else note(ui, 1, trouble(r->result));
        break;
    case KOC_ASK_KEY:
        if (r->result == KOC_OK) { (void)koc_choices_save(ui->folder, &ui->choices); finish(ui, r->key, r->address); }
        else if (r->result == KOC_REFUSED) {
            /* An ended login. The saved one is no use any more. */
            koc_account_forget(ui->folder); memset(&ui->account, 0, sizeof(ui->account));
            go(ui, KOC_SCREEN_SIGN_IN); note(ui, 1, "Your sign-in has ended. Sign in again with your phone.");
        } else note(ui, 1, trouble(r->result));
        break;
    default: break;
    }
    const int listed = r->ask == KOC_ASK_SERVERS && r->result == KOC_OK;
    memset(r, 0, sizeof(*r));
    if (next) ask(ui, next);
    else if (listed && ui->again) {
        ui->again = 0;
        if (ui->screen == KOC_SCREEN_SERVERS && ui->row < ui->count && ui->servers[ui->row].online && !strcmp(ui->servers[ui->row].name, ui->choices.server)) {
            pressed(ui, KOC_CROSS);
            snprintf(line, sizeof(line), "The game was updated. Going back to %.60s.", ui->choices.server); note(ui, 0, line);
        } else note(ui, 0, "The game was updated. Pick a server to go on.");
    }
}

const char *koc_ui_keyboard(const KocUi *ui)
{
    static const char *const titles[] = { NULL, "6-digit code from your phone", "Your player name", "Server address (such as 192.168.1.20:23600)", "Player name on this server" };
    return titles[ui->typing];
}

void koc_ui_typed(KocUi *ui, const char *typed)
{
    KocType what = ui->typing;
    char text[80] = "";
    size_t n = 0;

    ui->typing = KOC_TYPE_NOTHING; ui->dirty = 1; ui->offline = 0;
    if (!typed || !*typed) return;
    for (; *typed && n + 1 < sizeof(text); typed++) if (*typed != ' ') text[n++] = *typed;
    text[n] = 0;
    if (what == KOC_TYPE_CODE) {
        char digits[7]; int count = 0;
        for (n = 0; text[n]; n++) if (text[n] >= '0' && text[n] <= '9' && count < 7) { if (count < 6) digits[count] = text[n]; count++; }
        if (count != 6) { note(ui, 1, "The code has 6 numbers."); return; }
        memcpy(ui->digits, digits, 6); ui->cell = 5; sign_in(ui);
    } else if (what == KOC_TYPE_NAME) {
        if (!koc_plain_name(text, 3, 16) || strchr(text, '-')) { note(ui, 1, "Use 3 to 16 letters, numbers or underscores."); return; }
        keep(ui->name, sizeof(ui->name), text); ui->note[0] = 0;
    } else if (what == KOC_TYPE_ADDRESS) {
        if (!strchr(text, ':') && n + 7 < sizeof(text)) strcat(text, ":23600");
        if (strlen(text) >= sizeof(ui->choices.address) || !koc_plain_address(text)) { note(ui, 1, "That isn't an address. It looks like 192.168.1.20:23600."); return; }
        keep(ui->choices.address, sizeof(ui->choices.address), text); ui->note[0] = 0;
    } else if (what == KOC_TYPE_PLAYER) {
        if (!koc_plain_name(text, 3, 20)) { note(ui, 1, "Use 3 to 20 letters, numbers or underscores."); return; }
        keep(ui->choices.player, sizeof(ui->choices.player), text); ui->note[0] = 0;
    }
}

void koc_ui_no_keyboard(KocUi *ui) { ui->typing = KOC_TYPE_NOTHING; note(ui, 1, "The PS5's keyboard didn't open. Close the app and open it again."); }

void koc_ui_not_kept(KocUi *ui) { ui->start[0] = 0; note(ui, 1, "The game couldn't be started. Is the PS5's storage full?"); }

/* ---- drawing --------------------------------------------------------------------------------- */

enum { MARGIN = 120, WHITE = 0xf5f3ff, SOFT = 0xb9b3d6, DIM = 0x7d769f, PANEL = 0x2a2350, PANEL_UP = 0x3a3170, ACCENT = 0xffc83d,
       WARNING = 0xff8f7a, GOOD = 0x5fe0a8, INK = 0x171230 };

static uint32_t *canvas;

static uint32_t blend(uint32_t under, uint32_t over, unsigned a)
{
    unsigned b = 255 - a;
    return (((over >> 16 & 255) * a + (under >> 16 & 255) * b + 127) / 255) << 16 |
           (((over >> 8 & 255) * a + (under >> 8 & 255) * b + 127) / 255) << 8 | ((over & 255) * a + (under & 255) * b + 127) / 255;
}

static void dot(int x, int y, uint32_t colour, unsigned a)
{
    if (x >= 0 && y >= 0 && x < KOC_WIDTH && y < KOC_HEIGHT) { uint32_t *p = &canvas[y * KOC_WIDTH + x]; *p = blend(*p, colour, a) | 0xff000000u; }
}

static unsigned root(unsigned v) { unsigned r = 0; for (unsigned b = 1u << 15; b; b >>= 1) if ((r | b) * (r | b) <= v) r |= b; return r; }

/* How much of a pixel lies inside a circle's edge, 0..255: d2 and radius in 1/8 pixels. */
static unsigned cover(int dx, int dy, int radius) { int d = (int)root((unsigned)(dx * dx + dy * dy)) - radius; return d <= -4 ? 255 : d >= 4 ? 0 : (unsigned)(4 - d) * 255 / 8; }

/* A box with round corners. */
static void box(int x, int y, int w, int h, int r, uint32_t colour)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int cx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0, cy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
            dot(x + i, y + j, colour, cx && cy ? cover(cx * 8 - 4, cy * 8 - 4, r * 8) : 255);
        }
}

static void ring(int cx, int cy, int radius, int thick, uint32_t colour)
{
    for (int j = -radius - 1; j <= radius + 1; j++)
        for (int i = -radius - 1; i <= radius + 1; i++) {
            unsigned a = cover(i * 8, j * 8, radius * 8), b = cover(i * 8, j * 8, (radius - thick) * 8);
            if (a > b) dot(cx + i, cy + j, colour, a - b);
        }
}

/* A line with round ends. */
static void stroke(int x0, int y0, int x1, int y1, int thick, uint32_t colour)
{
    int dx = x1 - x0, dy = y1 - y0, whole = dx * dx + dy * dy, m = thick + 1;
    int left = (x0 < x1 ? x0 : x1) - m, right = (x0 > x1 ? x0 : x1) + m, top = (y0 < y1 ? y0 : y1) - m, bottom = (y0 > y1 ? y0 : y1) + m;
    for (int y = top; y <= bottom; y++)
        for (int x = left; x <= right; x++) {
            int t = (x - x0) * dx + (y - y0) * dy, px, py;
            t = t < 0 || !whole ? 0 : t > whole ? whole : t;
            px = whole ? 8 * x0 + 8 * t / whole * dx + 8 * t % whole * dx / whole : 8 * x0;
            py = whole ? 8 * y0 + 8 * t / whole * dy + 8 * t % whole * dy / whole : 8 * y0;
            dot(x, y, colour, cover(8 * x - px, 8 * y - py, thick * 4));
        }
}

/* The next letter of UTF-8 text as a place in the font; '?' for one it doesn't have. */
static int letter(const char **text)
{
    static const unsigned extra[] = { 0x2013, 0x2019, 0x2022, 0x2026 };
    const unsigned char *p = (const unsigned char *)*text;
    unsigned c = *p++, more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (more) { c &= 0x3fu >> more; while (more-- && (*p & 0xc0) == 0x80) c = c << 6 | (*p++ & 63); }
    *text = (const char *)p;
    if (c >= 32 && c < 127) return (int)c - 32;
    for (int i = 0; i < 4; i++) if (c == extra[i]) return 95 + i;
    return '?' - 32;
}

static int width(const KocFace *face, const char *text) { int w = 0; while (*text) w += face->glyphs[letter(&text)].advance; return w; }

/* y is the top of the line. Returns where the next letter would go. */
static int write_at(const KocFace *face, int x, int y, uint32_t colour, const char *text)
{
    while (*text) {
        const KocGlyph *g = &face->glyphs[letter(&text)];
        for (int j = 0; j < g->h; j++)
            for (int i = 0; i < g->w; i++) {
                unsigned a = koc_ink[g->at + (unsigned)(j * g->w + i)];
                if (a) dot(x + g->x + i, y + face->ascent + g->y + j, colour, a);
            }
        x += g->advance;
    }
    return x;
}

static void middle(const KocFace *face, int x, int y, uint32_t colour, const char *text) { write_at(face, x - width(face, text) / 2, y, colour, text); }

/* One line no wider than room; a longer one ends in three dots. */
static void clipped(const KocFace *face, int x, int y, int room, uint32_t colour, const char *text)
{
    char kept[96]; size_t n;
    snprintf(kept, sizeof(kept), "%s", text); n = strlen(kept);
    if (width(face, kept) > room) {
        do { while (n && (kept[n - 1] & 0xc0) == 0x80) n--; if (n) n--; kept[n] = 0; }
        while (n && width(face, kept) + face->glyphs[98].advance > room);
        if (n + 4 <= sizeof(kept)) memcpy(kept + n, "\xe2\x80\xa6", 4);
    }
    write_at(face, x, y, colour, kept);
}

/* Text over several lines, no wider than room. Returns the y after it. */
static int paragraph(const KocFace *face, int x, int y, int room, uint32_t colour, const char *text)
{
    char line[260] = "", tried[540];
    while (*text) {
        size_t n = strcspn(text, " ");
        snprintf(tried, sizeof(tried), "%s%s%.*s", line, line[0] ? " " : "", (int)n, text);
        if (line[0] && width(face, tried) > room) { write_at(face, x, y, colour, line); y += face->line; line[0] = 0; continue; }
        memcpy(line, tried, sizeof(line) - 1); text += n; text += strspn(text, " ");
    }
    if (line[0]) { write_at(face, x, y, colour, line); y += face->line; }
    return y;
}

/* One of the controller's four symbols, drawn round (cx, cy). */
static void symbol(uint32_t button, int cx, int cy)
{
    ring(cx, cy, 23, 2, DIM);
    if (button == KOC_CROSS) { stroke(cx - 8, cy - 8, cx + 8, cy + 8, 4, 0x8fb4ff); stroke(cx + 8, cy - 8, cx - 8, cy + 8, 4, 0x8fb4ff); }
    if (button == KOC_CIRCLE) ring(cx, cy, 11, 4, 0xff8f8f);
    if (button == KOC_SQUARE) { stroke(cx - 9, cy - 9, cx + 9, cy - 9, 4, 0xf0a0e0); stroke(cx + 9, cy - 9, cx + 9, cy + 9, 4, 0xf0a0e0); stroke(cx + 9, cy + 9, cx - 9, cy + 9, 4, 0xf0a0e0); stroke(cx - 9, cy + 9, cx - 9, cy - 9, 4, 0xf0a0e0); }
    if (button == KOC_TRIANGLE) { stroke(cx, cy - 11, cx + 11, cy + 8, 4, 0x7fe3c0); stroke(cx + 11, cy + 8, cx - 11, cy + 8, 4, 0x7fe3c0); stroke(cx - 11, cy + 8, cx, cy - 11, 4, 0x7fe3c0); }
}

static int hint(int x, uint32_t button, const char *text)
{
    symbol(button, x + 23, 990);
    return write_at(&koc_small, x + 60, 974, WHITE, text) + 56;
}

static void background(void)
{
    /* Evening over a city that isn't anyone's: a gradient, and blocks with a few lit windows. */
    for (int y = 0; y < KOC_HEIGHT; y++) {
        uint32_t c = blend(0x17112f, 0x3b1f5c, (unsigned)(y * 255 / KOC_HEIGHT)) | 0xff000000u;
        for (int x = 0; x < KOC_WIDTH; x++) canvas[y * KOC_WIDTH + x] = c;
    }
    unsigned seed = 7;
    for (int x = 0; x < KOC_WIDTH;) {
        int w = 70 + (int)((seed = seed * 1103515245u + 12345u) >> 16) % 90, h = 150 + (int)((seed = seed * 1103515245u + 12345u) >> 16) % 260;
        for (int y = KOC_HEIGHT - h; y < KOC_HEIGHT; y++) for (int i = 0; i < w - 6; i++) dot(x + i, y, 0x120d26, 120);
        for (int y = KOC_HEIGHT - h + 18; y < 860; y += 30)
            for (int i = 14; i < w - 24; i += 24)
                if (((seed = seed * 1103515245u + 12345u) >> 16) % 7 == 0) for (int k = 0; k < 120; k++) dot(x + i + k % 10, y + k / 10, ACCENT, 38);
        x += w;
    }
}

static void head(const char *title, const char *right)
{
    write_at(&koc_small, MARGIN, 66, ACCENT, "KNOCKOUT CITY");
    write_at(&koc_title, MARGIN, 104, WHITE, title);
    if (right) write_at(&koc_small, KOC_WIDTH - MARGIN - width(&koc_small, right), 66, SOFT, right);
}

static void step(int number, int y, const char *title, const char *more)
{
    char n[4]; snprintf(n, sizeof(n), "%d", number);
    box(740, y, 54, 54, 27, ACCENT); middle(&koc_strong, 767, y + 7, INK, n);
    write_at(&koc_strong, 820, y + 4, WHITE, title);
    if (more) write_at(&koc_small, 820, y + 48, SOFT, more);
}

/* A QR code in a white box, as large as fits. */
static void draw_link(const char *text, int x, int y, int size)
{
    uint64_t rows[KOC_QR_MAX];
    int n = koc_qr_make(text, rows), dot_size = n ? size / (n + 8) : 0, in = n ? (size - n * dot_size) / 2 : 0;
    box(x, y, size, size, 20, 0xffffff);
    for (int r = 0; r < n; r++) for (int c = 0; c < n; c++) if (rows[r] >> c & 1)
        for (int j = 0; j < dot_size; j++) for (int i = 0; i < dot_size; i++) canvas[(y + in + r * dot_size + j) * KOC_WIDTH + x + in + c * dot_size + i] = 0xff000000u;
}

static void draw_get(const KocUi *ui)
{
    static const char *const ways[2][2] = {
        { "Download it from Steam", "Scan a code with the Steam app on your phone, and the PS5 downloads the game." },
        { "Send it from a computer", "Open a page on the computer that has the game, and send it over your home network." },
    };
    head("Get the game", NULL);
    paragraph(&koc_body, MARGIN, 224, 1500, SOFT, "Knockout City is free on Steam. Its 23.5 GB of files need to be put on this PS5 once.");
    for (int i = 0; i < 2; i++) {
        int y = 380 + i * 196, here = i == ui->by_hand, w = KOC_WIDTH - 2 * MARGIN;
        if (here) box(MARGIN - 5, y - 5, w + 10, 176, 24, ACCENT);
        box(MARGIN, y, w, 166, 20, here ? PANEL_UP : PANEL);
        write_at(&koc_strong, MARGIN + 44, y + 38, WHITE, ways[i][0]);
        write_at(&koc_small, MARGIN + 44, y + 88, SOFT, ways[i][1]);
    }
}

static void draw_picture(const KocUi *ui)
{
    static const char *const kinds[KOC_PICTURES][3] = {
        { "FPS", "1080p", "The smoothest: up to 120 frames per second. All settings on low." },
        { "Performance", "1440p", "A sharper picture that stays close to 120. All settings on low." },
        { "Quality", "4K", "The best picture, with better shadows, lighting and effects. Fewer frames per second." },
    };
    head("How should the game look?", NULL);
    paragraph(&koc_body, MARGIN, 212, 1600, SOFT, ui->picture_later ? "This replaces the video settings you have now. It always starts in fullscreen." :
              "It starts in fullscreen. 120 frames per second needs a TV with 120 Hz; others show 60.");
    for (int i = 0; i < KOC_PICTURES; i++) {
        int y = 316 + i * 182, here = i == ui->picture, w = KOC_WIDTH - 2 * MARGIN;
        if (here) box(MARGIN - 5, y - 5, w + 10, 168, 24, ACCENT);
        box(MARGIN, y, w, 158, 20, here ? PANEL_UP : PANEL);
        write_at(&koc_strong, MARGIN + 44, y + 34, WHITE, kinds[i][0]);
        write_at(&koc_small, MARGIN + 44, y + 86, SOFT, kinds[i][2]);
        write_at(&koc_strong, MARGIN + w - 44 - width(&koc_strong, kinds[i][1]), y + 34, WHITE, kinds[i][1]);
    }
}

static void draw_drives(const KocUi *ui)
{
    int first = ui->drive >= ROWS ? ui->drive - ROWS + 1 : 0;
    head("Pick a drive for the game", NULL);
    for (int i = first; i < ui->drive_count && i < first + ROWS; i++) {
        const KocDrive *d = &ui->drives[i];
        int y = 224 + (i - first) * 106, here = i == ui->drive, w = KOC_WIDTH - 2 * MARGIN, fits = koc_game_fits(d);
        char name[48], line[48], size[16];
        if (here) box(MARGIN - 5, y - 5, w + 10, 102, 20, ACCENT);
        box(MARGIN, y, w, 92, 16, here ? PANEL_UP : PANEL);
        snprintf(name, sizeof(name), "%s", d->name); if (name[0] >= 'a' && name[0] <= 'z') name[0] = (char)(name[0] - 32);
        write_at(&koc_strong, MARGIN + 36, y + 24, fits ? WHITE : DIM, name);
        if (!fits) write_at(&koc_small, MARGIN + 740, y + 29, WARNING, "Not enough room");
        else if (d->here) { snprintf(line, sizeof(line), "%s of the game is here already", amount(size, d->here)); write_at(&koc_small, MARGIN + 740, y + 29, GOOD, line); }
        if (d->free == UINT64_MAX) continue;
        snprintf(line, sizeof(line), "%s free", amount(size, d->free));
        write_at(&koc_small, MARGIN + w - 36 - width(&koc_small, line), y + 29, fits ? WHITE : SOFT, line);
    }
}

/* How far the game's files are. Returns the y below it. */
static int draw_progress(int y, const char *file, int part, int parts, uint64_t received, uint64_t total, uint64_t rate)
{
    char line[120], one[16], two[16];
    int w = KOC_WIDTH - 2 * MARGIN, percent = total ? (int)(received * 100 / total) : 0, full = total ? (int)(received * (uint64_t)w / total) : 0;
    snprintf(line, sizeof(line), "%d%%", percent > 100 ? 100 : percent); write_at(&koc_digit, MARGIN, y, WHITE, line);
    if (parts) { snprintf(line, sizeof(line), "%s, file %d of %d", file, part, parts); write_at(&koc_small, KOC_WIDTH - MARGIN - width(&koc_small, line), y + 62, SOFT, line); }
    box(MARGIN, y + 124, w, 28, 14, PANEL); if (full >= 28) box(MARGIN, y + 124, full > w ? w : full, 28, 14, ACCENT);
    int x = write_at(&koc_body, MARGIN, y + 178, WHITE, amount(one, received));
    snprintf(line, sizeof(line), " of %s", amount(two, total)); x = write_at(&koc_body, x, y + 178, WHITE, line);
    if (rate && total > received) {
        unsigned minutes = (unsigned)((total - received) / rate / 60 + 1);
        if (minutes > 90) snprintf(line, sizeof(line), " at %u MB/s, about %u hours left", (unsigned)(rate / 1000000u), (minutes + 30) / 60);
        else snprintf(line, sizeof(line), " at %u MB/s, about %u minute%s left", (unsigned)(rate / 1000000u), minutes, minutes == 1 ? "" : "s");
        write_at(&koc_body, x, y + 178, SOFT, line);
    }
    return y + 250;
}

static const char *drive_name(const KocUi *ui, char out[48])
{
    const char *name = ui->drive < ui->drive_count ? ui->drives[ui->drive].name : "";
    snprintf(out, 48, "%s%.40s", strncmp(name, "the ", 4) ? "the " : "", name); return out;
}

static void draw_import(const KocUi *ui)
{
    enum { SIZE = 518 };
    const KocImport *in = &ui->import;
    char address[40], link[64], line[160], on[48];
    snprintf(address, sizeof(address), "%s:%u", in->host, in->port);
    if (in->received) {
        int y;
        head(in->active ? "The game is coming in" : "Waiting for the computer", NULL);
        y = draw_progress(236, in->file, in->part, in->parts, in->received, in->total, in->active ? in->rate : 0);
        if (in->active) { write_at(&koc_small, MARGIN, y, SOFT, "Leave the page open, and keep the computer awake."); return; }
        paragraph(&koc_body, MARGIN, y, 1500, SOFT, "The connection was lost. If the page doesn't go on by itself, open it again and send the game again. It goes on where it stopped.");
        y = write_at(&koc_strong, MARGIN, y + 110, WHITE, address); y = write_at(&koc_body, y + 60, 596, SOFT, "Code"); write_at(&koc_strong, y + 16, 596, WHITE, in->key);
        return;
    }
    head("Send the game from a computer", NULL);
    if (in->failed) return;
    if (!in->host[0]) { paragraph(&koc_body, MARGIN, 236, 1300, SOFT, in->port ? "The PS5 isn't connected to a network. Connect it in the PS5's settings, and this goes on by itself." : "One moment\xe2\x80\xa6"); return; }
    snprintf(link, sizeof(link), "http://%s/?key=%s", address, in->key);
    draw_link(link, MARGIN, 236, SIZE);
    middle(&koc_small, MARGIN + SIZE / 2, 236 + SIZE + 22, SOFT, "or scan this with a phone or tablet");
    step(1, 236, "Open this address on the computer that has the game", NULL);
    write_at(&koc_title, 820, 290, WHITE, address);
    step(2, 420, "Enter this code there", NULL);
    snprintf(line, sizeof(line), "%.3s %.3s", in->key, in->key + 3); write_at(&koc_title, 820, 474, WHITE, line);
    step(3, 604, "Choose the game's folder and send it", "The page shows where Steam keeps it.");
    snprintf(line, sizeof(line), "The game goes onto %s.", drive_name(ui, on)); write_at(&koc_small, 820, 764, SOFT, line);
}

static void draw_steam(const KocUi *ui)
{
    enum { SIZE = 518 };
    const KocSteam *in = &ui->steam;
    char line[160], on[48];
    if (in->phase == KOC_STEAM_LOADING || in->phase == KOC_STEAM_CHECKING) {
        head(in->phase == KOC_STEAM_CHECKING ? "Checking the game" : "Downloading the game", NULL);
        int y = draw_progress(236, in->file, in->part, in->parts, in->received, in->total, in->rate);
        paragraph(&koc_small, MARGIN, y, 1500, SOFT, in->phase == KOC_STEAM_CHECKING ? "Making sure every file is right. This takes a few minutes." :
                  "Leave the app open. If it stops, open the app again and pick Steam once more: it goes on where it stopped.");
        return;
    }
    head("Download the game from Steam", NULL);
    if (in->phase == KOC_STEAM_SCAN && in->link[0]) {
        draw_link(in->link, MARGIN, 236, SIZE);
        step(1, 236, "Open the Steam app on your phone", "Sign in there first if you haven't yet.");
        step(2, 366, "Tap the shield at the bottom, then scan this code", "It's called Steam Guard. Use the app's own scanner, not the phone's camera.");
        step(3, 496, "Say yes on your phone", "Your password never reaches the PS5, and the sign-in isn't kept.");
        if (in->message[0]) { write_at(&koc_strong, 820, 656, GOOD, in->message); return; }
        snprintf(line, sizeof(line), "The game goes onto %s.", drive_name(ui, on)); write_at(&koc_small, 820, 656, SOFT, line);
        return;
    }
    if (in->phase == KOC_STEAM_FAILED) paragraph(&koc_body, MARGIN, 236, 1500, WARNING, in->message);
    else
        write_at(&koc_body, MARGIN, 236, SOFT, in->message[0] ? in->message : in->phase == KOC_STEAM_SIGNING_IN ? "Signing in to Steam\xe2\x80\xa6" : in->phase == KOC_STEAM_PREPARING ? "Asking Steam for the game\xe2\x80\xa6" : "Connecting to Steam\xe2\x80\xa6");
}

static void draw_sign_in(const KocUi *ui)
{
    enum { DOT = 14, QUIET = 4 };
    int size = (KOC_QR + 2 * QUIET) * DOT, x = MARGIN, y = 236;
    char line[64]; int players = 0;
    for (int i = 0; i < ui->count; i++) players += ui->servers[i].players;
    snprintf(line, sizeof(line), players == 1 ? "%d player online now" : "%d players online now", players);
    head("Sign in to play online", players > 0 ? line : NULL);
    box(x, y, size, size, 20, 0xffffff);
    for (int r = 0; r < KOC_QR; r++) for (int c = 0; c < KOC_QR; c++) if (koc_qr[r] >> (KOC_QR - 1 - c) & 1)
        for (int j = 0; j < DOT; j++) for (int i = 0; i < DOT; i++) canvas[(y + (QUIET + r) * DOT + j) * KOC_WIDTH + x + (QUIET + c) * DOT + i] = 0xff000000u;
    middle(&koc_small, x + size / 2, y + size + 22, SOFT, "or go to");
    middle(&koc_strong, x + size / 2, y + size + 58, WHITE, &KOC_LOGIN_PAGE[8]);
    step(1, 236, "Scan the code with your phone", "Your phone's camera is enough.");
    step(2, 346, "Sign in, or create a free account", "It only needs your email. There's no password.");
    step(3, 456, "Enter the 6 numbers your phone shows", NULL);
    for (int i = 0; i < 6; i++) {
        int cx = 820 + i * 142 + (i > 2 ? 26 : 0), here = i == ui->cell;
        char d[2] = { ui->digits[i], 0 };
        if (here) box(cx - 5, 545, 126, 166, 20, ACCENT);
        box(cx, 550, 116, 156, 16, here ? PANEL_UP : PANEL);
        if (d[0]) middle(&koc_digit, cx + 58, 582, WHITE, d); else box(cx + 38, 626, 40, 6, 3, DIM);
        if (here) { stroke(cx + 48, 532, cx + 58, 522, 5, ACCENT); stroke(cx + 58, 522, cx + 68, 532, 5, ACCENT); stroke(cx + 48, 726, cx + 58, 736, 5, ACCENT); stroke(cx + 58, 736, cx + 68, 726, 5, ACCENT); }
    }
    write_at(&koc_small, 820, 764, SOFT, "Up and down change a number, left and right move.");
}

static void draw_name(const KocUi *ui)
{
    head("Choose your player name", NULL);
    paragraph(&koc_body, MARGIN, 236, 1300, SOFT, "This is the name other players see on every Pirate Radio server. It can't be changed later. Use 3 to 16 letters, numbers or underscores.");
    box(MARGIN, 440, 900, 130, 20, PANEL);
    write_at(&koc_title, MARGIN + 36, 466, ui->name[0] ? WHITE : DIM, ui->name[0] ? ui->name : "Your name");
}

static void draw_servers(KocUi *ui)
{
    char line[96];
    int total = rows(ui);
    snprintf(line, sizeof(line), "Signed in as %.60s", ui->account.name);
    head("Pick a server", line);
    if (ui->row < ui->first) ui->first = ui->row;
    if (ui->row >= ui->first + ROWS) ui->first = ui->row - ROWS + 1;
    if (ui->first + ROWS > total) ui->first = total > ROWS ? total - ROWS : 0;
    for (int i = ui->first; i < total && i < ui->first + ROWS; i++) {
        int y = 224 + (i - ui->first) * 106, here = i == ui->row, w = KOC_WIDTH - 2 * MARGIN;
        if (here) box(MARGIN - 5, y - 5, w + 10, 102, 20, ACCENT);
        box(MARGIN, y, w, 92, 16, here ? PANEL_UP : PANEL);
        if (i == ui->count) {
            write_at(&koc_strong, MARGIN + 36, y + 24, WHITE, "Private server");
            write_at(&koc_small, MARGIN + 740, y + 29, SOFT, ui->choices.address[0] ? ui->choices.address : "Play on your own server, without signing in");
            continue;
        }
        const KocServer *s = &ui->servers[i];
        box(MARGIN + 36, y + 38, 16, 16, 8, s->online ? GOOD : DIM);
        clipped(&koc_strong, MARGIN + 76, y + 24, 620, s->online ? WHITE : DIM, s->name);
        write_at(&koc_small, MARGIN + 740, y + 29, SOFT, !strcmp(s->region, "NA") ? "North America" : !strcmp(s->region, "EU") ? "Europe" : s->region);
        if (s->online) snprintf(line, sizeof(line), "%d of %d players", s->players, s->places); else snprintf(line, sizeof(line), "Offline");
        write_at(&koc_small, MARGIN + w - 36 - width(&koc_small, line), y + 29, s->online && s->players ? WHITE : SOFT, line);
    }
    if (total > ROWS) {
        int h = ROWS * 106 - 14; box(KOC_WIDTH - 84, 224, 8, h, 4, PANEL); box(KOC_WIDTH - 84, 224 + h * ui->first / total, 8, h * ROWS / total, 4, SOFT);
    }
}

static void draw_private(const KocUi *ui)
{
    head("Private server", NULL);
    paragraph(&koc_body, MARGIN, 224, 1300, SOFT, "Play on a server you or a friend runs. You don't need an account for this.");
    box(MARGIN, 360, 1100, 120, 20, PANEL); write_at(&koc_small, MARGIN + 36, 372, SOFT, "Server address"); write_at(&koc_strong, MARGIN + 36, 416, ui->choices.address[0] ? WHITE : DIM, ui->choices.address[0] ? ui->choices.address : "Not set");
    box(MARGIN, 510, 1100, 120, 20, PANEL); write_at(&koc_small, MARGIN + 36, 522, SOFT, "Player name"); write_at(&koc_strong, MARGIN + 36, 566, WHITE, ui->choices.player);
}

void koc_ui_draw(KocUi *ui, uint32_t *pixels, uint32_t *scenery)
{
    static const uint32_t *painted;
    KocAsk doing = ui->queued ? ui->queued : ui->request.ask;
    int x = MARGIN, busy = ui->waiting && !ui->quiet;

    if (painted != scenery) { canvas = scenery; background(); painted = scenery; }
    canvas = pixels; memcpy(pixels, scenery, (size_t)KOC_WIDTH * KOC_HEIGHT * 4);
    switch (ui->screen) {
    case KOC_SCREEN_GET: draw_get(ui); break;
    case KOC_SCREEN_DRIVE: draw_drives(ui); break;
    case KOC_SCREEN_IMPORT: draw_import(ui); break;
    case KOC_SCREEN_STEAM: draw_steam(ui); break;
    case KOC_SCREEN_PICTURE: draw_picture(ui); break;
    case KOC_SCREEN_SIGN_IN: draw_sign_in(ui); break;
    case KOC_SCREEN_NAME: draw_name(ui); break;
    case KOC_SCREEN_SERVERS: draw_servers(ui); break;
    case KOC_SCREEN_PRIVATE: draw_private(ui); break;
    case KOC_SCREEN_SIGN_OUT:
        head("Sign out?", NULL);
        paragraph(&koc_body, MARGIN, 236, 1300, SOFT, "This removes your sign-in from this PS5. Your Pirate Radio account stays, and you can sign in again any time with your phone.");
        break;
    }
    if (busy || ui->start[0]) {
        const char *text = ui->start[0] ? "Starting the game\xe2\x80\xa6" : doing == KOC_ASK_SERVERS ? "Looking for servers\xe2\x80\xa6" :
                           doing == KOC_ASK_KEY ? "Joining\xe2\x80\xa6" : doing == KOC_ASK_REGISTER ? "Creating your player\xe2\x80\xa6" : "Signing in\xe2\x80\xa6";
        static const signed char at[12][2] = { {0,-20},{10,-17},{17,-10},{20,0},{17,10},{10,17},{0,20},{-10,17},{-17,10},{-20,0},{-17,-10},{-10,-17} };
        for (int i = 0; i < 12; i++) { int age = (ui->frame - i + 12) % 12; box(MARGIN + 24 + at[i][0] - 3, 990 + at[i][1] - 3, 7, 7, 3, blend(0x4a3f78, ACCENT, (unsigned)(255 - age * 21))); }
        write_at(&koc_body, MARGIN + 72, 970, WHITE, text);
        ui->dirty = 0;
        return;
    }
    const char *more = ui->screen == KOC_SCREEN_IMPORT ? ui->import.message : ui->screen == KOC_SCREEN_STEAM && ui->steam.phase == KOC_STEAM_LOADING ? ui->steam.message : "";
    if (ui->note[0]) write_at(&koc_small, MARGIN, 884, ui->bad ? WARNING : SOFT, ui->note);
    else if (more[0]) write_at(&koc_small, MARGIN, 884, WARNING, more);
    write_at(&koc_small, KOC_WIDTH - MARGIN - width(&koc_small, "OPTIONS  PS5 settings"), 974, SOFT, "OPTIONS  PS5 settings");
    if (ui->screen == KOC_SCREEN_PICTURE)
        write_at(&koc_small, MARGIN, 924, SOFT, "Anonymous logs help to fix problems. No names or sign-ins are in them. Press OPTIONS to turn them off.");
    switch (ui->screen) {
    case KOC_SCREEN_GET: hint(x, KOC_CROSS, "Select"); break;
    case KOC_SCREEN_DRIVE: x = hint(x, KOC_CROSS, "Use this drive"); hint(x, KOC_CIRCLE, "Back"); break;
    case KOC_SCREEN_IMPORT: hint(x, KOC_CIRCLE, ui->import.active ? "Stop" : "Back"); break;
    case KOC_SCREEN_STEAM: hint(x, KOC_CIRCLE, ui->steam.phase == KOC_STEAM_LOADING ? "Stop" : "Back"); break;
    case KOC_SCREEN_PICTURE: x = hint(x, KOC_CROSS, "Use this"); if (ui->picture_later) hint(x, KOC_CIRCLE, "Back"); break;
    case KOC_SCREEN_SIGN_IN: x = hint(x, KOC_CROSS, ui->cell == 5 || (ui->digits[ui->cell] && ui->digits[ui->cell + 1]) ? "Sign in" : "Next"); x = hint(x, KOC_CIRCLE, "Erase"); x = hint(x, KOC_TRIANGLE, "Use the keyboard"); hint(x, KOC_SQUARE, "Private server"); break;
    case KOC_SCREEN_NAME: x = hint(x, KOC_CROSS, ui->name[0] ? "Create my player" : "Type a name"); if (ui->name[0]) x = hint(x, KOC_TRIANGLE, "Change it"); hint(x, KOC_CIRCLE, "Back"); break;
    case KOC_SCREEN_SERVERS: x = hint(x, KOC_CROSS, ui->row == ui->count ? "Open" : "Join"); x = hint(x, KOC_SQUARE, "Refresh"); x = hint(x, KOC_CIRCLE, "Picture"); hint(x, KOC_TRIANGLE, "Sign out"); break;
    case KOC_SCREEN_PRIVATE: x = hint(x, KOC_CROSS, ui->choices.address[0] ? "Start the game" : "Enter the address"); x = hint(x, KOC_SQUARE, "Change address"); x = hint(x, KOC_TRIANGLE, "Change name"); hint(x, KOC_CIRCLE, "Back"); break;
    case KOC_SCREEN_SIGN_OUT: x = hint(x, KOC_CROSS, "Sign out"); hint(x, KOC_CIRCLE, "Keep me signed in"); break;
    }
    ui->dirty = 0;
}
