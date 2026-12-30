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
# After an update the game restarts itself, which ends in a crash here. So when it ends right after saying so, the title
# starts over instead of closing. A few times at most, so that it can never go round and round.
change('typedef struct PwFdForward {', """static _Atomic uint64_t koc_restarting;
static int koc_back;

typedef struct PwFdForward {""")
change('            PS5LOG_LOG("%s %s", forward->tag, buffer);\n', '            PS5LOG_LOG("%s %s", forward->tag, buffer);\n            if (strstr(buffer, "Restarting game_app")) koc_restarting = now_ns();\n')
change('    if (!app && single_program()) {\n', '    if (!app && single_program() && !koc_back) {\n')
change('    restart_title(NULL, launch.cycle + 1u, "wine-exit");\n', """    if (koc_restarting && now_ns() - koc_restarting < 30000000000ull && launch.cycle < 3) {
        koc_start_again(library_root);
        koc_back = 1;
        restart_title(NULL, launch.cycle + 1u, "game-update");
        koc_back = 0;
    }
    restart_title(NULL, launch.cycle + 1u, "wine-exit");
""")
# The start screen (signin/): sign in and pick a server, before the game's own process.
change('#include "../include/prospero_win.h"\n', '#include "../include/prospero_win.h"\n#include "../koc/koc_game.h"\n#include "../koc/koc_ps5.h"\n#include "../koc/koc_splash.h"\n')
# The game is on whichever drive the player picked: both processes look, and put its place into the profile.
change('/* ---- library ---', """static void koc_place(void)
{
    for (uint32_t i = 0; i < library.count; i++) {
        PwAppProfile *app = &library.entries[i].profile.app;
        if (library.entries[i].status == PW_OK && !strcmp(app->id, fixed_profile) && !PW_WINE64_SCRIPT)
            PS5LOG_LOG("PW_WINE64 start game found=%d at=%s", koc_game_apply(app->executable, sizeof(app->executable), app->working_directory,
                       sizeof(app->working_directory)), app->working_directory);
    }
}

/* ---- library ---""")
change('    status = pw_wine_library_load(&library, library_root);\n', '    koc_start_display();\n    status = pw_wine_library_load(&library, library_root);\n    koc_place();\n')
# While the game loads: its picture, fading in, instead of a ring on black.
change('    if (!loading->pixels) {\n        void *pixels', """    {
        static uint64_t koc_from;
        if (!koc_from) koc_from = now;
        const uint64_t koc_ms = (now - koc_from) / 1000000ull;
        const uint32_t *art = koc_splash(library_root, koc_ms, (uint32_t)(koc_ms / PW_WINE64_SPINNER_STEP_MS));
        if (art) {
            loading->step++;
            loading->next_ns = now + (koc_ms < KOC_SPLASH_FADE_MS ? 33 : PW_WINE64_SPINNER_STEP_MS) * 1000000ull;
            *frame = (PwPresentFrame){ (const uint8_t *)art, KOC_SPLASH_WIDTH, KOC_SPLASH_HEIGHT, KOC_SPLASH_WIDTH * 4, PW_PRESENT_BGRX8 };
            return frame;
        }
    }
    if (!loading->pixels) {
        void *pixels""")
change('/* ---- early fault report', """/* Knockout City: sign in to Pirate Radio and pick a server, or a private one. Test builds go straight to the game. */
static void koc_log(const char *line) { PS5LOG_LOG("PW_WINE64 start %s", line); }
static void koc_tick(void) { pw_diagnostics_tick(now_ns()); }
static void koc_first(const char *id)
{
    const PwGameProfile *game = pw_wine_library_find(&library, id);
    const KocStart first = { library_root, { "/app0" PW_WINE64_RUNTIME, PW_SANDBOX_APP0 PW_WINE64_RUNTIME },
                             game ? game->app.arguments : "", koc_log, koc_tick };
    if (!PW_WINE64_SCRIPT) { (void)koc_start_screen(&first); koc_place(); }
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
# The app's own settings over the game, and its anonymous reports (port/, portkit/, TELEMETRY.md).
change('#include "../koc/koc_splash.h"\n', '#include "../koc/koc_splash.h"\n#include "../koc/koc_port.h"\n')
change('#define PS5LOG_LOG(...) pw_diagnostics_log(__VA_ARGS__)\n', """#define PS5LOG_LOG(...) koc_log_line(__VA_ARGS__)
#include <stdarg.h>
#include <stdio.h>
#include "../koc/koc_port.h"
__attribute__((format(printf, 1, 2))) static void koc_log_line(const char *format, ...)
{
    char line[PS5LOG_MAX_LINE];
    va_list arguments;
    va_start(arguments, format); (void)vsnprintf(line, sizeof(line), format, arguments); va_end(arguments);
    pw_diagnostics_log("%s", line);
    koc_port_line(line);
}
""")
change('/* Wine ends the process with exit()', """/* The player asked the menu to start over: to the same server, or to the start screen. */
static void koc_over(void)
{
    const int again = koc_port_again();
    koc_port_end(again || (koc_restarting && now_ns() - koc_restarting < 30000000000ull));
    if (!again) return;
    if (again == KOC_AGAIN_SERVER) koc_start_again(library_root);
    koc_back = 1;
    restart_title(NULL, launch.cycle, "player");
    koc_back = 0;
}

/* Wine ends the process with exit()""")
change('    PS5LOG_LOG("PW_WINE64 exit sink_calls=%lu", sink_calls);\n', '    PS5LOG_LOG("PW_WINE64 exit sink_calls=%lu", sink_calls);\n    koc_over();\n')
change('            restart_title(NULL, launch.cycle + 1u, "close-timeout");\n', '            koc_over();\n            restart_title(NULL, launch.cycle + 1u, "close-timeout");\n')
change('    status = pw_wine_start_load(&start, &config, &ops);\n', '    if (!PW_WINE64_SCRIPT) koc_port_begin(library_root);\n    status = pw_wine_start_load(&start, &config, &ops);\n')
change('        if (!close_requested &&\n            (combo_ticks', '        if (!close_requested &&\n            (koc_port_again() || combo_ticks')
change('combo_ticks ? "combo" : "deadline"', 'koc_port_again() ? "menu" : combo_ticks ? "combo" : "deadline"')
# While the menu is open, and until its buttons are let go, the game sees a controller nobody touches.
change("""        /* XInput controller 0: the DualSense, and in a script build the
""", """        if (pad_read && !PW_WINE64_SCRIPT) {
            const KocPortPad koc_pad = { pad.intercepted ? 0 : pad.core.previous_buttons, pad.left_stick.x, pad.left_stick.y };
            if (koc_port_tick(&koc_pad, now / 1000000ull)) {
                game_pad = pad;
                game_pad.core.previous_buttons = game_pad.core.pressed_edges = game_pad.core.released_edges = 0;
                game_pad.left_stick.x = game_pad.left_stick.y = 0x80;
                game_pad.right_stick.x = game_pad.right_stick.y = 0x80;
                game_pad.l2 = game_pad.r2 = 0;
                seen = &game_pad;
                direct = 0;
            }
        }
        /* XInput controller 0: the DualSense, and in a script build the
""")
open(p, 'w').write(s)
# The PS5's keyboard in the middle of the screen: its place is given for a screen of 1920x1080, and 0,0 is the top left.
p = 'native/pw_osk_ps5.c'; s = open(p).read()
change('    osk->param.horizontal_alignment = SCE_IME_ALIGN_CENTER;\n', '    osk->param.posx = 960.0f;\n    osk->param.posy = 540.0f;\n    osk->param.horizontal_alignment = SCE_IME_ALIGN_CENTER;\n')
open(p, 'w').write(s)
# The Enter after a typed line waits until the game has taken the last letters, and is held as long as a finger would.
p = 'src/pw_osk.c'; s = open(p).read()
change('    if (osk->ups) let_go = osk->up[0].vk;\n', '''    if (osk->ups && osk->up[0].vk == VK_RETURN) {
        static unsigned held;
        if (++held < 4) return 0;
        held = 0;
    }
    if (osk->ups) let_go = osk->up[0].vk;
''')
change('    if (osk->enter && let_go != VK_RETURN) {\n', '''    if (osk->enter && let_go != VK_RETURN) {
        static unsigned waited;
        if (++waited < 10) return count;
        waited = 0;
''')
open(p, 'w').write(s)
p = 'tools/build_native_local.sh'; s = open(p).read()
change('    wine/ps5/pw_wine_prx.c\n)', '    wine/ps5/pw_wine_prx.c\n    koc/koc_ps5.c koc/koc_ui.c koc/koc_api.c koc/koc_net.c koc/koc_qr_make.c\n    koc/koc_game.c koc/koc_picture.c koc/koc_import.c koc/koc_steam.c koc/koc_unpack.c koc/koc_inflate.c koc/koc_splash.c\n    koc/koc_port.c koc/koc_scrub.c koc/koc_kit_telemetry.c koc/koc_kit_ui.c koc/koc_kit_settings.c koc/koc_kit_jpeg.c\n    koc/zlib_inflate.c koc/zlib_inftrees.c koc/zlib_inffast.c koc/zlib_adler32.c\n)')
change('        -I"$root/native/ps5log"', '        -I"$root/koc" -I"$root/native/ps5log"')
# Several at a time.
change('    "${cc[@]}" -std=c11 "${common[@]}" -c "$root/$source" -o "$object"\n', '    [ "$(jobs -rp | wc -l)" -lt 10 ] || wait -n\n    "${cc[@]}" -std=c11 "${common[@]}" -c "$root/$source" -o "$object" & compiling+=($!)\n')
change('    objects+=("$object")\ndone\n', '    objects+=("$object")\ndone\nfor one in "${compiling[@]}"; do wait "$one"; done\n')
open(p, 'w').write(s)
PY
rm -rf koc; mkdir koc; cp "$APP"/signin/*.c "$APP"/signin/*.h "$APP"/port/*.c "$APP"/port/*.h koc/; cp -r "$APP/portkit" koc/portkit; cp -r "$APP/portkit/ps5kit" koc/ps5kit
for one in telemetry ui settings jpeg_encode; do
    { printf '#pragma clang diagnostic ignored "-Weverything"\n'; [ $one != telemetry ] || printf '#include "kit-net.h"\n'; printf '#include "portkit/%s.c"\n' $one; } > koc/koc_kit_${one%_encode}.c
done
 rm -f koc/make-font.c koc/koc_gnutls.h
mkdir koc/third_party; cp -r "$APP"/signin/third_party/{lzma,zstd,zlib} koc/third_party/
for one in inflate inftrees inffast adler32; do
    printf '#define Z_SOLO\n#define NO_GZIP\n#define HAVE_MEMCPY\n#include <string.h>\n#pragma clang diagnostic ignored "-Weverything"\n#include "third_party/zlib/%s.c"\n' $one > koc/zlib_$one.c
done
python3 "$APP/signin/make-page.py" "$APP/signin/page.html" koc/koc_page.h
G=$APP/release/PPSA99995/win/wine/lib/wine/x86_64-unix/libgnutls.prx
python3 "$APP/signin/make-gnutls.py" "$G" koc/koc_net.c koc/koc_gnutls.h
export PS5_NATIVE_FOUNDATION=$F PW_FOUNDATION_READY=1 PS5LOG_DEV_CONF=/nonexistent
export PW_TITLE_ID=$TITLE PW_TITLE_NAME="Knockout City" PW_FIXED_PROFILE=knockout-city \
       PW_DATA_ROOT=/data/homebrew/$TITLE/resources PW_LAPY_RELEASE=local PW_LAPY_LOCAL=$H
bash tools/build_native_local.sh
# A call the console gives no app would crash it (docs/WINE_PS5_BUILD.md, "Imports a title does not get").
NEEDED=$(for o in build/native/obj/koc_*.o; do nm --undefined-only "$o"; done | awk '{print $2}' | sort -u)
for bad in statvfs fstatvfs statfs fstatfs fchdir openat fstatat link symlink readlink ptrace umask setjmp longjmp; do
    ! grep -qx "$bad" <<<"$NEEDED" || { echo "the start screen uses $bad, which an app doesn't have"; exit 1; }
done
rm tools/build_native_local.sh
O="$APP/out/${KOC_OUT:-title}"; rm -rf "$O"; mkdir -p "$O/sce_sys"
cp dist/$TITLE/eboot.bin dist/$TITLE/lapy.elf "$O/"; cp dist/$TITLE/sce_sys/* "$O/sce_sys/"; cp "$H/lapy-manifest.json" "$O/"
ls -la "$O" "$O/sce_sys"; cat "$O/sce_sys/param.json"
