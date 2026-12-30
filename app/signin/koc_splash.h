/* What is on the screen while the game loads: its picture, fading in, with a small ring turning in a corner. */
#ifndef KOC_SPLASH_H
#define KOC_SPLASH_H
#include <stdint.h>

enum { KOC_SPLASH_WIDTH = 1920, KOC_SPLASH_HEIGHT = 1080, KOC_SPLASH_FADE_MS = 1400 };
/* The picture (B,G,R,X rows) that long after the first one, or NULL when folder has no splash.qoi. */
const uint32_t *koc_splash(const char *folder, uint64_t ms, uint32_t step);
#endif
