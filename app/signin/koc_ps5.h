/* The start screen on the console: shown by the title before it starts the game (build-title.sh puts it there). */
#ifndef KOC_PS5_H
#define KOC_PS5_H
#include <stddef.h>

typedef struct {
    const char *folder;             /* the title's data, where the account is kept */
    const char *runtimes[2];        /* where libgnutls.prx may be */
    const char *arguments;          /* the profile's start options: the private server's defaults */
    void (*log)(const char *line);  /* never given a name, a code, a login or a key */
    void (*tick)(void);
} KocStart;

/* Shows the screen until the player has picked where to play, and leaves the game's start options for the next
 * process. 0 when the game should start with the profile's own: the screen could not be shown, or the folder
 * holds "koc-skip" (one start only; play.py writes it). */
int koc_start_screen(const KocStart *start);
/* Lets the game have 120 Hz: once /data is there. */
void koc_start_display(void);
/* In the game's process, before the title starts over: the next start screen goes back to the same server by itself. */
void koc_start_again(const char *folder);
/* In the game's process: takes those start options, once. 0 when there are none. */
int koc_start_take(const char *folder, char *line, size_t size);
#endif
