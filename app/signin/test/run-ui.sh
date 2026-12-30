#!/bin/bash
# The start screen's tests and pictures, in WSL: bash signin/test/run-ui.sh   -> out/signin-screens/*.png
set -e
D="$(cd "$(dirname "$0")" && pwd)"; O=/dev/shm/koc-ui; rm -rf $O; mkdir -p $O/pictures "$D/../../out/signin-screens"
gcc -std=c11 -D_GNU_SOURCE -g -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $O/ui-test "$D/ui-test.c" "$D/../koc_ui.c" "$D/../koc_api.c"
$O/ui-test $O/pictures
python3 - $O/pictures "$D/../../out/signin-screens" <<'PY'
import glob, os, struct, sys, zlib
for f in glob.glob(sys.argv[1] + "/*.raw"):
    b = open(f, "rb").read(); w, h = 1920, 1080; r, g, bl = b[2::4], b[1::4], b[0::4]; rows = bytearray()
    for y in range(h):
        line = bytearray(w * 3); line[0::3], line[1::3], line[2::3] = r[y * w:(y + 1) * w], g[y * w:(y + 1) * w], bl[y * w:(y + 1) * w]; rows += b"\0" + line
    c = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(os.path.join(sys.argv[2], os.path.basename(f)[:-4] + ".png"), "wb").write(b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(bytes(rows), 6)) + c(b"IEND", b""))
PY
