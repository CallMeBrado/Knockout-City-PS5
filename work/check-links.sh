#!/bin/bash
# Follows the game's path with the console's own link reader, for the old and the corrected drive-link file.
set -e
T=$(mktemp -d); W="/mnt/d/Knockout City PS5/app/prospero-win/wine/ps5"
for f in pw_wine_cwd.c pw_wine_cwd.h; do tr -d '\r' < "$W/$f" > $T/$f; done
cat > $T/t.c <<'EOS'
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "pw_wine_cwd.h"
static void go(const char *d, const char *t) { char p[1200], o[1024]; pw_cwd_links_parse(d, t, strlen(t));
    snprintf(p, sizeof p, "%s/z:/mnt/ext1/KnockoutCity/game/KnockoutCity.exe", d);
    int r = pw_cwd_follow(p, 1, o, sizeof o); printf("%s: ", d); for (char *c = r ? "failed" : o; *c; c++) *c == '\r' ? printf("<CR>") : putchar(*c); puts(""); }
int main(void) { go("/old", "c:\t../drive_c\r\nz:\t/\r\n"); go("/new", "c:\t../drive_c\nz:\t/\n"); }
EOS
gcc -w -D_GNU_SOURCE -I$T $T/t.c $T/pw_wine_cwd.c -o $T/t -lpthread && $T/t; rm -r $T
