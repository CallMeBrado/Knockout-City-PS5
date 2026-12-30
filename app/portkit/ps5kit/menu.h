/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The port settings menu (Pokopia: hold the touch pad), drawn in the keyboard's style over the
 * game. It lists the port's settings (settings.h) and edits a copy; the port applies and saves
 * them when it closes. Optionally shows the Updates page from telemetry.h's update check. */
#ifndef PS5KIT_MENU_H
#define PS5KIT_MENU_H

#include "ps5kit/settings.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    Ps5kitSettings values;
    const char *title;   /* "Port settings" */
    const char *hint;    /* small text at the top right, or NULL */
    bool confirm_cross;  /* Cross changes and Circle closes (else the other way round) */
    bool show_updates;   /* an "Updates" row opening the update page (telemetry.h) */
    const char *version; /* the port's version, for the Updates page */
    const char *update_how; /* "Update World at War (PS5) in RecompStore." */
    unsigned row;        /* selected row: the settings, then Updates, then Close */
    int held_dx, held_dy;
    uint64_t next_repeat_ms;
    bool updates;        /* the Updates page is showing; back returns to the list */
    unsigned scroll;     /* the Updates page's first line of notes */
    int action;          /* an ACTION setting's index once A picks it, else -1; the port resets it */
} Ps5kitMenu;

typedef enum { PS5KIT_MENU_OPEN, PS5KIT_MENU_CLOSED } Ps5kitMenuState;

void ps5kit_menu_init(Ps5kitMenu *menu, const Ps5kitSettings *settings, const char *title, bool confirm_cross);
/* One pad sample (PS5KIT_PAD_* bits, left stick). Confirm or Left/Right change the selected value;
 * back, OPTIONS or the touch pad close; *changed is set when the picture must be redrawn. */
Ps5kitMenuState ps5kit_menu_input(Ps5kitMenu *menu, uint64_t buttons, uint64_t previous, int lx, int ly,
                                  uint64_t now_ms, bool *changed);
/* Draws the whole panel (width x height, 4-byte pixels, B,G,R,A when bgra). */
void ps5kit_menu_draw(const Ps5kitMenu *menu, uint8_t *pixels, unsigned width, unsigned height, bool bgra);

#ifdef __cplusplus
}
#endif
#endif
