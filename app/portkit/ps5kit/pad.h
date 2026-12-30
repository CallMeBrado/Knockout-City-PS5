/* SPDX-License-Identifier: GPL-3.0-or-later */
/* DualSense input, rumble and light bar for PS5 ports.
 * From the Pokopia port (horizon/hid_ps4.c), with the game-specific button
 * mapping and light-bar table left to the port. */
#ifndef PS5KIT_PAD_H
#define PS5KIT_PAD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Kit button bits, named after the PlayStation buttons. A port maps these to
 * its guest's own pad layout (Xbox 360 XINPUT_GAMEPAD bits, Switch Npad...). */
enum {
    PS5KIT_PAD_CROSS = 1u << 0,
    PS5KIT_PAD_CIRCLE = 1u << 1,
    PS5KIT_PAD_SQUARE = 1u << 2,
    PS5KIT_PAD_TRIANGLE = 1u << 3,
    PS5KIT_PAD_L1 = 1u << 4,
    PS5KIT_PAD_R1 = 1u << 5,
    PS5KIT_PAD_L2 = 1u << 6,
    PS5KIT_PAD_R2 = 1u << 7,
    PS5KIT_PAD_L3 = 1u << 8,
    PS5KIT_PAD_R3 = 1u << 9,
    PS5KIT_PAD_OPTIONS = 1u << 10,
    PS5KIT_PAD_TOUCH_PAD = 1u << 11,
    PS5KIT_PAD_LEFT = 1u << 12,
    PS5KIT_PAD_UP = 1u << 13,
    PS5KIT_PAD_RIGHT = 1u << 14,
    PS5KIT_PAD_DOWN = 1u << 15,
};

typedef struct {
    uint32_t buttons;       /* PS5KIT_PAD_* */
    int32_t lx, ly, rx, ry; /* -32767..32767, up positive */
    uint8_t l2, r2;         /* analog triggers, 0..255 */
    bool connected;
} Ps5kitPadState;

/* The foreground user's pad, in vibration mode 2 (the DualSense ignores
 * scePadSetVibration until then). A handle >= 0, or a negative status. */
int ps5kit_pad_open(void);
void ps5kit_pad_close(int handle);

/* False when the read failed; a disconnected pad reads true with connected unset. */
bool ps5kit_pad_read(int handle, Ps5kitPadState *state);

/* Motor strengths 0..255 (large/low-frequency, small/high-frequency). */
bool ps5kit_pad_vibrate(int handle, uint8_t large, uint8_t small);
/* The PS5 drops a vibration value that is not re-sent within a few frames:
 * call this once a frame while rumble may be active. */
void ps5kit_pad_refresh(void);
/* Pokopia's curve for games that send light rumble amplitudes (0..1): below
 * 0.005 is off, above that it starts at a felt floor and rises 2.5x as fast. */
uint8_t ps5kit_pad_motor_curve(float amplitude);

/* Light bar 0xRRGGBB; reset hands it back to the system colour. */
bool ps5kit_pad_light_bar(int handle, uint32_t rgb);
bool ps5kit_pad_light_bar_reset(int handle);

#ifdef __cplusplus
}
#endif
#endif
