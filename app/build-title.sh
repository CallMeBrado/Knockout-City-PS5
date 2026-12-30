#!/bin/bash
# Builds the Knockout City title: prospero-win v0.3.0 as an app that starts one game, under its own title ID.
# Output: out/title/{eboot.bin,lapy.elf,sce_sys}
# KOC_OUT=title-test PW_WINE64_SCRIPT=1 PW_WINE64_SCRIPT_CYCLES=1 builds a test version that plays back resources/pw_script_input.
set -euo pipefail
. "$(dirname "$0")/env.sh"
TITLE=PPSA94050
fresh_copy foundation "$FOUNDATION_PIN" & fresh_copy prospero-win v0.3.0 & fresh_copy lapy v0.3.2-experimental & wait

# The pinned PS5 SDK and zlib (checksums are in the base's own script), kept on D: between builds.
F=$T/foundation
if [ ! -x "$PS5_PAYLOAD_SDK/bin/prospero-lld" ]; then
    mkdir -p "$F/.deps/native"
    [ ! -f "$APP/downloads/ps5-payload-sdk.zip" ] || { cp "$APP/downloads/ps5-payload-sdk.zip" "$F/.deps/native/"; (cd "$F/.deps/native" && echo "8cfbc7cd5811e719eb4f0c47eea668d3dc7b40bc8ab11c4a5031d40c23ec02da  ps5-payload-sdk.zip" | sha256sum -c - && unzip -q -o ps5-payload-sdk.zip); }
    bash "$F/tools/setup-native-dependencies.sh" >/dev/null
    cp -n "$F/.deps/native/ps5-payload-sdk.zip" "$APP/downloads/" || true
fi
[ -f "$F/runtime/libc.prx" ] || bash "$F/tools/rebuild-libc.sh"

# The helper that lets the app use the console's folders serves one title ID, so it is built for this one.
cd "$T/lapy"
make -s owned-helper TARGET_TITLE=$TITLE LOGGING_CLIENT="$T/prospero-win/native/ps5log"
H=$T/helper; rm -rf "$H"; mkdir -p "$H"
cp build/owned_root_helper-$TITLE/lapy.elf build/owned_root_helper-$TITLE/lapy-manifest.json "$H/"
printf '{"tag_name":"v0.3.2-experimental built for %s","draft":false}\n' $TITLE > "$H/release.json"

cd "$T/prospero-win"; git checkout -q -- .
# Use that helper in place of the published one, which only serves prospero-win's own title.
python3 - <<'PY'
s = open('tools/build_native.sh').read()
old = ('python3 "$root/tools/fetch_lapy_helper.py" \\\n'
       '    --repo mpereiraesaa/PS5-Lapy-JB-Daemon --tag "$lapy_release" \\\n'
       '    --sha256 "$lapy_elf_sha256" --out "$helper_download"\n')
assert s.count(old) == 1, 'fetch step not found in tools/build_native.sh'
open('tools/build_native_local.sh', 'w').write(s.replace(old, 'cp "$PW_LAPY_LOCAL"/* "$helper_download"/\n'))
PY
# The controller goes to the game every 4 ms instead of every 16: at 120 frames a second a frame is 8 ms.
python3 - <<'PY'
p = 'native/wine64_main.c'; s = open(p).read()
def change(old, new):
    global s
    assert s.count(old) == 1, old
    s = s.replace(old, new)
change('enum { PW_WINE64_MAX_FRAME', """/* Knockout City: between two ticks of the title's loop, the controller's latest state still reaches the game.
 * Only the state: the presses the loop acts on itself keep coming from its own read. */
extern int scePadReadState(int32_t, PwPadPs5Data *);
static void koc_wait_tick(const PwPadPs5 *pad, int direct, void (*set_pad)(const PwWinePad *), unsigned us)
{
    static PwPadPs5 quick;
    for (unsigned spent = 0; spent < us; spent += 4000) {
        PwPadPs5Data latest;
        PwWinePad state;
        usleep(4000);
        if (PW_WINE64_SCRIPT || !direct || !set_pad || spent + 4000 >= us || scePadReadState(pad->pad_handle, &latest) != 0 ||
            !latest.connected || (latest.buttons & 0x80000000u)) continue;
        quick = *pad;
        quick.core.previous_buttons = latest.buttons;
        quick.left_stick = latest.left_stick; quick.right_stick = latest.right_stick;
        quick.l2 = latest.l2; quick.r2 = latest.r2;
        if (pw_wine_game_pad(&quick, &state)) set_pad(&state);
    }
}

enum { PW_WINE64_MAX_FRAME""")
change('        const PwPadPs5 *seen = &pad;\n', '        const PwPadPs5 *seen = &pad;\n        int direct = pad_read && !pad.intercepted && pad.core.connected;\n')
change('            seen = &game_pad;\n', '            seen = &game_pad;\n            direct = direct && !neutral && held == pad.core.previous_buttons;\n')
change('if (!presented) usleep(PW_WINE64_TICK_US);', 'if (!presented) koc_wait_tick(&pad, direct, set_pad, PW_WINE64_TICK_US);')
# The start screen (signin/): sign in and pick a server, before the game's own process.
change('#include "../include/prospero_win.h"\n', '#include "../include/prospero_win.h"\n#include "../koc/koc_ps5.h"\n')
change('/* ---- early fault report', """/* Knockout City: sign in to Pirate Radio and pick a server, or a private one. Test builds go straight to the game. */
static void koc_log(const char *line) { PS5LOG_LOG("PW_WINE64 start %s", line); }
static void koc_tick(void) { pw_diagnostics_tick(now_ns()); }
static void koc_first(const char *id)
{
    const PwGameProfile *game = pw_wine_library_find(&library, id);
    const KocStart first = { library_root, { "/app0" PW_WINE64_RUNTIME, PW_SANDBOX_APP0 PW_WINE64_RUNTIME },
                             game ? game->app.arguments : "", koc_log, koc_tick };
    if (!PW_WINE64_SCRIPT) (void)koc_start_screen(&first);
}

/* ---- early fault report""")
change('            if (!strcmp(catalog[i].id, fixed_profile)) restart_title(&catalog[i], launch.cycle, "fixed-profile");\n',
       '            if (!strcmp(catalog[i].id, fixed_profile)) {\n                koc_first(catalog[i].id);\n'
       '                restart_title(&catalog[i], launch.cycle, "fixed-profile");\n            }\n')
# The game's start options are the ones the screen left. They hold the key that signs in, so no log gets them.
change('    static char argument_words[PW_APP_ARGUMENTS_CAPACITY];\n', '    static char argument_words[720], koc_line[720];\n')
change('        int words = pw_wine_launch_split(game->app.arguments, argument_words,',
       '        const char *arguments = koc_start_take(library_root, koc_line, sizeof(koc_line)) ? koc_line : game->app.arguments;\n'
       '        int words = pw_wine_launch_split(arguments, argument_words,')
change('PS5LOG_LOG("PW_WINE64 arguments refused: %s", game->app.arguments);', 'PS5LOG_LOG("PW_WINE64 arguments refused");')
change('PS5LOG_LOG("PW_WINE64 arguments words=%d line=%s", words, game->app.arguments);', 'PS5LOG_LOG("PW_WINE64 arguments words=%d from=%s", words, arguments == koc_line ? "start" : "profile");')
open(p, 'w').write(s)
p = 'tools/build_native_local.sh'; s = open(p).read()
change('    wine/ps5/pw_wine_prx.c\n)', '    wine/ps5/pw_wine_prx.c\n    koc/koc_ps5.c koc/koc_ui.c koc/koc_api.c koc/koc_net.c\n)')
open(p, 'w').write(s)
PY
rm -rf koc; mkdir koc; cp "$APP"/signin/*.c "$APP"/signin/*.h koc/; rm -f koc/make-font.c koc/koc_gnutls.h
G=$APP/release/PPSA99995/win/wine/lib/wine/x86_64-unix/libgnutls.prx
python3 "$APP/signin/make-gnutls.py" "$G" koc/koc_net.c koc/koc_gnutls.h
export PS5_NATIVE_FOUNDATION=$F PW_FOUNDATION_READY=1 PS5LOG_DEV_CONF=/nonexistent
export PW_TITLE_ID=$TITLE PW_TITLE_NAME="Knockout City" PW_FIXED_PROFILE=knockout-city \
       PW_DATA_ROOT=/data/homebrew/$TITLE/resources PW_LAPY_RELEASE=local PW_LAPY_LOCAL=$H
bash tools/build_native_local.sh
rm tools/build_native_local.sh
O="$APP/out/${KOC_OUT:-title}"; rm -rf "$O"; mkdir -p "$O/sce_sys"
cp dist/$TITLE/eboot.bin dist/$TITLE/lapy.elf "$O/"; cp dist/$TITLE/sce_sys/* "$O/sce_sys/"; cp "$H/lapy-manifest.json" "$O/"
ls -la "$O" "$O/sce_sys"; cat "$O/sce_sys/param.json"
