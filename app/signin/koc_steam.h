/* Downloads the game from Steam onto one of the PS5's drives, signed in with a phone: Steam shows this app a QR
 * code, and the player's own Steam app says yes to it. Nothing of the sign-in is kept. */
#ifndef KOC_STEAM_H
#define KOC_STEAM_H
#include "koc_game.h"
#include <stdint.h>

typedef enum {
    KOC_STEAM_CONNECTING, KOC_STEAM_SCAN, KOC_STEAM_SIGNING_IN, KOC_STEAM_PREPARING, KOC_STEAM_LOADING, KOC_STEAM_CHECKING, KOC_STEAM_DONE, KOC_STEAM_FAILED
} KocSteamPhase;

typedef struct {
    KocSteamPhase phase;
    char link[96];                  /* for the QR code, while phase is SCAN */
    char file[32]; int part, parts;
    uint64_t received, total, rate;
    char message[120];              /* what went wrong, or what it waits for */
} KocSteam;

/* 0, or 1 while an earlier download is still ending: then try again a little later. */
int koc_steam_start(const KocDrive *drive);
int koc_steam_busy(void);
void koc_steam_poll(KocSteam *out);
/* Ends it, without waiting. What was downloaded stays, and the next start goes on from there. */
void koc_steam_stop(void);
#endif
