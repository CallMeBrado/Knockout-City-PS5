/* The app's own settings, its anonymous reports and the server's messages: the PS5 port kit (portkit/) put into this
 * title. What is sent is in TELEMETRY.md. */
#ifndef KOC_PORT_H
#define KOC_PORT_H
#include <stdint.h>

#define KOC_VERSION "0.9.2"

/* The controller as the title read it, in scePadRead's bits; the menu takes away what isn't meant for the game. */
typedef struct { uint32_t held; uint8_t lx, ly; } KocPortPad;
enum { KOC_AGAIN_NO, KOC_AGAIN_SERVER, KOC_AGAIN_START };

/* folder: the title's data. In the game's process, before Wine starts. */
void koc_port_begin(const char *folder);
/* On the start screen: only the settings. */
void koc_port_start_screen(const char *folder);
/* Every turn of the title's loop. 1 while the controller belongs to the menu, also until its buttons are let go. */
int koc_port_tick(const KocPortPad *pad, uint64_t now_ms);
/* Start screen: opens the menu, and the picture to show while it is open (else NULL). changed: draw it again. */
void koc_port_open(void);
const uint32_t *koc_port_panel(uint32_t *width, uint32_t *height, int *changed);
/* The player asked for the game to start over: KOC_AGAIN_. */
int koc_port_again(void);
/* One line of the title's log, from any thread. Only the kinds that TELEMETRY.md names go into a report. */
void koc_port_line(const char *line);
/* The game is over: the last report. expected: it was closed, or starts over. */
void koc_port_end(int expected);
/* Before the game starts: a picture preset picked in the menu. -1 when there is none. */
int koc_port_picture_take(const char *folder);
#endif
