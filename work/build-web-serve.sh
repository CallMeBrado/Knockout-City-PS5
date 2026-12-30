#!/bin/bash
# Builds PC5's own web page server for this computer, so the kit is tested against PC5's real code.
# The store, Steam and HTTPS sources need mbedTLS and aren't used by the test: they are left out.
# Needs work/pc5-src and work/prospero-win (v0.2.0 with PC5's patches). Compiles from memory, 8 at a time.
set -eu
W="/mnt/d/Knockout City PS5/work"
T=$(mktemp -d /dev/shm/koc-kit.XXXXXX); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/pc5" "$T/pw" "$T/obj" "$W/build"
(cd "$W/pc5-src" && tar cf - title tests/test.sh tests/pc5_ftp_host.c third_party/fribidi-1.0.18) | tar xf - -C "$T/pc5" &
(cd "$W/prospero-win" && tar cf - src include wine/ps5 $(ls native/*.h) native/pw_wine_library.c) | tar xf - -C "$T/pw" &
wait
cd "$T/pc5"
sed -i 's/\r$//' tests/test.sh
export T
cat > "$T/one.sh" <<'EOS'
f=$1; o="$T/obj/$(basename "$f" .c).o"
gcc -std=gnu11 -w -D_GNU_SOURCE -D_DEFAULT_SOURCE -DPC5_WEB_SERVE -DFRIBIDI_LIB_STATIC -Ititle -I"$T/pw/src" -I"$T/pw/native" \
    -I"$T/pw/include" -I"$T/pw/wine/ps5" -Ithird_party/fribidi-1.0.18/lib -Ithird_party/fribidi-1.0.18/pc5-config -O0 -g \
    -c "$f" -o "$o" 2>"$o.err" || echo "left out: $(basename "$f"): $(grep -m1 error "$o.err" | cut -c1-140)"
EOS
upstream=()
eval "$(sed -n '/^web_sources=(/,/)$/p' tests/test.sh)"
printf '%s\n' "${web_sources[@]}" "$T"/pw/src/pw_{game_profile,app_profile,profile_catalog,result}.c "$T/pw/native/pw_wine_library.c" \
    third_party/fribidi-1.0.18/lib/*.c | xargs -P 8 -n 1 bash "$T/one.sh"
gcc "$T"/obj/*.o -lm -lpthread -no-pie -Wl,--unresolved-symbols=ignore-all -o "$W/build/web-serve"
ls -la "$W/build/web-serve"
