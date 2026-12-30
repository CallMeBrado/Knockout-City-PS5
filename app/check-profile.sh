#!/bin/bash
# Reads the app's profile with prospero-win's own parser, as the console will.
set -e
. "$(dirname "$0")/env.sh"
fresh_copy prospero-win v0.3.0; cd $T/prospero-win
cat > $T/check.c <<'EOS'
#include <stdio.h>
#include "pw_wine_library.h"
#include "pw_wine_launch.h"
int main(int c, char **v) {
    static PwWineLibrary l; pw_wine_library_load(&l, v[1]);
    for (unsigned i = 0; i < l.count; i++) { const PwGameProfile *g = &l.entries[i].profile;
        printf("%s: %s | id=%s | exe=%s | %ux%u | input=%d | dll=%s\n  args=%s\n  winedebug=%s\n", l.entries[i].file, pw_result_name(l.entries[i].status), g->app.id,
               g->app.executable, g->display.width, g->display.height, (int)g->input.mode, g->app.dll_overrides, g->app.arguments, g->winedebug);
        printf("  thread_scheduling=%d debug_env=%u\n", (int)g->runtime.thread_scheduling, (unsigned)g->debug_env_count);
        for (unsigned k = 0; k < g->debug_env_count; k++) printf("    %s=%s\n", g->debug_env[k].name, g->debug_env[k].value);
        char dir[512]; if (!pw_wine_launch_host_dir("/prefix", g->app.working_directory, dir, sizeof dir)) printf("  folder on the console=%s\n", dir); }
    return l.count != 1 || l.entries[0].status != PW_OK; }
EOS
gcc -std=gnu11 -w -D_GNU_SOURCE -Isrc -Inative -Iinclude -Iwine/ps5 $T/check.c native/pw_wine_library.c src/pw_result.c src/pw_game_profile.c src/pw_app_profile.c src/pw_profile_catalog.c src/pw_wine_launch.c -o $T/check
$T/check "${1:-$APP/out/PPSA94050/resources}"
