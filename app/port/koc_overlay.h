/* What the title and the layer in the game's own calls (layer/vulkan-1.c) share: a picture to show over the game, and
 * how the game is running, and small pictures of the game for the reports. Both are in one process; the layer finds this through PW_KOC_OVERLAY, its address in hex. */
#ifndef KOC_OVERLAY_H
#define KOC_OVERLAY_H
#include <stdint.h>
enum { KOC_OVERLAY_MAGIC = 0x4b4f4332, KOC_PANEL_WIDTH = 1280, KOC_PANEL_HEIGHT = 1260,
       KOC_SHOT_WIDTH = 1280, KOC_SHOT_HEIGHT = 720 };
typedef struct {
    uint32_t magic;
    /* From the title. */
    uint32_t show_fps;
    uint32_t show;                  /* 0 nothing, 1 the panel in the middle, 2 a band at the top */
    uint32_t sequence;              /* odd while the picture is being drawn; another number for another picture */
    uint32_t width, height;         /* of the picture; rows follow each other without a gap */
    uint64_t pixels;                /* B,G,R,X, room for KOC_PANEL_WIDTH x KOC_PANEL_HEIGHT */
    /* From the layer. */
    uint32_t screen_width, screen_height, frames, fps;
    /* A picture of the game: the title asks with a new number in shot_want; the layer answers with that number in
     * shot_done. shot_width is 0 when there is none. The title sets shot_reading while it reads shot_pixels (B,G,R,X,
     * rows without a gap, room for KOC_SHOT_WIDTH x KOC_SHOT_HEIGHT), and asks for the next one only after that. */
    uint32_t shot_want, shot_done, shot_width, shot_height, shot_reading, unused;
    uint64_t shot_pixels;
} KocOverlay;
/* On a 4K picture each of the panel's pixels is drawn twice as large. */
static inline uint32_t koc_overlay_scale(uint32_t screen_height) { return screen_height >= 1800 ? 2 : 1; }
#endif
