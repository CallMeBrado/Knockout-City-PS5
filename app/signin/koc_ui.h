/* The start screen: get the game's files, sign in to Pirate Radio with a phone, pick a server, or play on a private one.
 * Everything but the console itself: the caller hands in the controller and the keyboard's text, runs the
 * request it asks for on another thread, and shows the picture. */
#ifndef KOC_UI_H
#define KOC_UI_H
#include "koc_api.h"
#include "koc_import.h"
#include "koc_steam.h"
#include <stdint.h>

enum { KOC_WIDTH = 1920, KOC_HEIGHT = 1080 };
/* scePadRead's buttons. */
enum { KOC_UP = 0x10, KOC_RIGHT = 0x20, KOC_DOWN = 0x40, KOC_LEFT = 0x80, KOC_TRIANGLE = 0x1000, KOC_CIRCLE = 0x2000,
       KOC_CROSS = 0x4000, KOC_SQUARE = 0x8000, KOC_OPTIONS = 0x8 };

typedef enum { KOC_SCREEN_GET, KOC_SCREEN_DRIVE, KOC_SCREEN_IMPORT, KOC_SCREEN_STEAM, KOC_SCREEN_PICTURE, KOC_SCREEN_SIGN_IN, KOC_SCREEN_NAME, KOC_SCREEN_SERVERS, KOC_SCREEN_PRIVATE, KOC_SCREEN_SIGN_OUT } KocScreen;
typedef enum { KOC_ASK_NOTHING, KOC_ASK_SERVERS, KOC_ASK_LOGIN, KOC_ASK_REGISTER, KOC_ASK_KEY } KocAsk;
typedef enum { KOC_TYPE_NOTHING, KOC_TYPE_CODE, KOC_TYPE_NAME, KOC_TYPE_ADDRESS, KOC_TYPE_PLAYER } KocType;

/* One request: filled in here, run by koc_ui_run() on any thread, taken back by koc_ui_answer(). */
typedef struct {
    KocAsk ask;
    int result, detail, count;
    char code[8], name[24], address[64], key[512], message[120];
    KocAccount account;
    KocServer servers[KOC_SERVERS_MAX];
} KocRequest;

typedef struct {
    const char *folder;                 /* where the account and the choices are kept */
    KocScreen screen;
    KocAccount account;                 /* no name: not signed in */
    KocChoices choices;
    char digits[6], name[24];           /* 0 for an empty box */
    int cell, row, first, loaded;
    KocServer servers[KOC_SERVERS_MAX]; int count;
    char note[160]; int bad;            /* the line above the buttons; bad: in the warning colour */
    /* waiting: 1 to be taken, 2 being run (then request belongs to that thread); quiet: the list renews itself
     * behind the screen; queued: asked for meanwhile, and next. */
    KocRequest request; int waiting, quiet, offline; KocAsk queued; char join[64];
    KocType typing;                     /* the caller opens the keyboard, then koc_ui_typed() */
    uint32_t held, repeat; uint64_t repeat_at, renew_at, now;
    int dirty, frame;
    int picture, picture_later;         /* the highlighted one; asked for from the list of servers */
    int again;                          /* join the last server as soon as the list is there; any button stops it */
    /* Getting the game: the way, then the drive when there are several; both are shown until the game is there. */
    KocDrive drives[KOC_DRIVES_MAX]; int drive_count, drive, by_hand, sure;
    KocImport import; KocSteam steam; uint64_t shown_at;
    char start[680];                    /* set: the game's start options, and the screen is done */
} KocUi;

/* args: the app's own start options, whose private server is the first suggestion. */
void koc_ui_open(KocUi *ui, const char *folder, const char *args);
/* The game isn't there: first of all, get it. The caller looks at the drives while the first two screens are up,
 * and runs the import or the download while koc_ui_getting() asks for it, telling how it goes. */
void koc_ui_need_game(KocUi *ui);
/* The game closed for its own update: back to where the player was. */
void koc_ui_again(KocUi *ui, int private_server);
void koc_ui_drives(KocUi *ui, const KocDrive *drives, int count);
typedef enum { KOC_GET_NOTHING, KOC_GET_DRIVES, KOC_GET_IMPORT, KOC_GET_STEAM } KocGetting;
KocGetting koc_ui_getting(const KocUi *ui, KocDrive *drive);
void koc_ui_import(KocUi *ui, const KocImport *now);
void koc_ui_steam(KocUi *ui, const KocSteam *now);
/* The held buttons, once a tick; the arrows repeat. */
void koc_ui_pad(KocUi *ui, uint32_t held, uint64_t now_ms);
/* A request to run now, or NULL. The caller runs it once and answers. */
KocRequest *koc_ui_request(KocUi *ui);
void koc_ui_run(KocRequest *request);
void koc_ui_answer(KocUi *ui);
/* What the keyboard should ask for, or NULL; typed: its text, or NULL when it was closed. */
const char *koc_ui_keyboard(const KocUi *ui);
void koc_ui_typed(KocUi *ui, const char *text);
/* The console wouldn't open it. */
void koc_ui_no_keyboard(KocUi *ui);
/* The start options couldn't be handed to the game: back to the screen. */
void koc_ui_not_kept(KocUi *ui);
/* Draws the screen (B,G,R,X rows, KOC_WIDTH x KOC_HEIGHT). scenery: as much room, kept from call to call. */
void koc_ui_draw(KocUi *ui, uint32_t *pixels, uint32_t *scenery);
#endif
