/* Which lines of the log may go into an anonymous report, and what is taken out of them. */
#ifndef KOC_SCRUB_H
#define KOC_SCRUB_H
#include <stddef.h>
typedef struct { char names[4][64]; unsigned count, after_crash, alive; int crashed; } KocScrub;
/* A name to take out wherever it stands. */
void koc_scrub_name(KocScrub *scrub, const char *name);
/* 1 when the line may be sent, as it is in out. */
int koc_scrub(KocScrub *scrub, const char *line, char *out, size_t size);
#endif
