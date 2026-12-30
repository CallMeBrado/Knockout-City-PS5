/* The report's filter: invented lines first, then, with a file named, what is left of a real log (to stdout). */
#include "../koc_scrub.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static KocScrub s;
static const char *through(const char *line) { static char out[1200]; return koc_scrub(&s, line, out, sizeof(out)) ? out : NULL; }
#define IS(line, want) do { const char *got = through(line); if (!got || strcmp(got, want)) { printf("FAIL %s -> %s\n", line, got ? got : "(none)"); return 1; } } while (0)
#define NO(line) do { const char *got = through(line); if (got) { printf("FAIL sent: %s\n", got); return 1; } } while (0)
int main(int argc, char **argv)
{
    koc_scrub_name(&s, "Some Player");
    NO("STDOUT x: note: game-0-online: auth succeeded for user: OtherName (ko id: OtherName#1234)");
    IS("WINE koc-layer: swapchain some player othername", "WINE koc-layer: swapchain <name> <name>");
    IS("PW_WINE64 x 193.2.3.4:23600 and 0x0000000140000000 deadbeef01234567", "PW_WINE64 x <address>:23600 and 0x0000000140000000 <key>");
    IS("STDOUT error: Third#99 broke", "STDOUT error: <name> broke");
    IS("WINE wine: Unhandled page fault on write access to 000000656D616E67", "WINE wine: Unhandled page fault on write access to 000000656D616E67"); s.crashed = 0;
    NO("STDOUT deadbeef01234567 -username=abc"); NO("PW_WINE64 arguments words=5"); NO("PW_WINE64 hid open user=5083"); NO("STDOUT hello"); NO("something else");
    NO("STDOUT error: game-0-online: party with Bob");
    assert(!s.crashed); IS("STDOUT error: EXCEPTION_ACCESS_VIOLATION (write 0x656d)", "STDOUT error: EXCEPTION_ACCESS_VIOLATION (write 0x656d)"); assert(s.crashed);
    IS("STDOUT KnockoutCity.exe +0x12", "STDOUT KnockoutCity.exe +0x12");
    for (int i = 1; i < argc; i++) {
        char line[4096]; FILE *f = fopen(argv[i], "r"); int in = 0, sent = 0;
        memset(&s, 0, sizeof(s));
        while (f && fgets(line, sizeof(line), f)) {
            char *at = line; line[strcspn(line, "\r\n")] = 0;
            for (int k = 0; k < 3 && at; k++) { at = strchr(at, ' '); if (at) at++; }
            if (!at) continue;
            in++; const char *got = through(at); if (got) { sent++; puts(got); }
        }
        if (f) fclose(f);
        fprintf(stderr, "%s: %d of %d lines\n", argv[i], sent, in);
    }
    fprintf(stderr, "filter: all good\n"); return 0;
}
