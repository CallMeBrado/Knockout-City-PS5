/* SPDX-License-Identifier: GPL-3.0-or-later */
/* On-screen keyboard drawn by the port and driven by the pad, from the Pokopia port (R86). It
 * stands in for the console's own keyboard when the game asks for text (WaW: XShowKeyboardUI
 * for clan tags, server and file names). */
#ifndef PS5KIT_OSK_H
#define PS5KIT_OSK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { PS5KIT_OSK_TEXT = 128, PS5KIT_OSK_TITLE = 128 };

typedef struct {
    char text[PS5KIT_OSK_TEXT + 1]; /* ASCII */
    unsigned length, max_length, min_length;
    char title[PS5KIT_OSK_TITLE + 1];
    unsigned row, key;
    bool shift;
    bool confirm_cross; /* Cross selects and Circle deletes (else the other way round) */
    /* auto-repeat of the held direction */
    int held_dx, held_dy;
    uint64_t next_repeat_ms;
} Ps5kitOsk;

typedef enum { PS5KIT_OSK_OPEN, PS5KIT_OSK_DONE, PS5KIT_OSK_CANCELLED } Ps5kitOskState;

void ps5kit_osk_init(Ps5kitOsk *osk, const char *title, unsigned max_length, unsigned min_length,
                     bool confirm_cross);
/* One pad sample: buttons held now and before (PS5KIT_PAD_* bits), left stick -32767..32767 with
 * up positive. Confirm selects, the other face button deletes, Triangle shifts, Square types a
 * space, OPTIONS finishes, the touch pad cancels. Sets *changed when the picture must be redrawn. */
Ps5kitOskState ps5kit_osk_input(Ps5kitOsk *osk, uint64_t buttons, uint64_t previous, int lx, int ly,
                                uint64_t now_ms, bool *changed);

/* Draws the title band (width x top rows) followed by the keyboard panel
 * (width x bottom rows) into one buffer of 4-byte pixels, B,G,R,A when bgra. */
void ps5kit_osk_draw(const Ps5kitOsk *osk, uint8_t *pixels, unsigned width, unsigned top, unsigned bottom,
                     bool bgra, uint64_t now_ms);

/* A notice band (width x height, for the top of the screen): a small caption (the port's name)
 * above the text, both ASCII. Used for the server's notices (telemetry.h). */
void ps5kit_notice_draw(const char *caption, const char *text, uint8_t *pixels, unsigned width, unsigned height,
                        bool bgra);

#ifdef __cplusplus
}
#endif
#endif
