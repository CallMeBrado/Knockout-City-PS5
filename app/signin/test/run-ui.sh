#!/bin/bash
# The start screen's tests and pictures, in WSL: bash signin/test/run-ui.sh   -> out/signin-screens/*.png
set -e
D="$(cd "$(dirname "$0")" && pwd)"; O=/dev/shm/koc-ui; rm -rf $O; mkdir -p $O/pictures "$D/../../out/signin-screens"
gcc -std=c11 -D_GNU_SOURCE -g -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $O/ui-test "$D/ui-test.c" "$D/../koc_ui.c" "$D/../koc_api.c" "$D/../koc_qr_make.c" "$D/../koc_game.c" "$D/../koc_picture.c"
$O/ui-test $O/pictures
python3 "$D/pictures.py" $O/pictures "$D/../../out/signin-screens"
