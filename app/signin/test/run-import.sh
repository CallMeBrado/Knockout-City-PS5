#!/bin/bash
# The import's tests, in WSL as root: bash signin/test/run-import.sh
set -e
D="$(cd "$(dirname "$0")" && pwd)"; O=/dev/shm/koc-import; mkdir -p $O/koc/test $O/native/ps5log; cp "$D"/../*.[ch] $O/koc/; cp "$D"/*.[ch] $O/koc/test/; cp "$D/../../prospero-win/native/ps5log/ps5log_ps5_net.h" $O/native/ps5log/
python3 "$D/../make-page.py" "$D/../page.html" $O/koc/koc_page.h
cd $O/koc; gcc -std=c11 -D_GNU_SOURCE '-Dsin_len=sin_zero[0]' -g -O2 -Wall -Wextra -Werror ${KOC_SAN--fsanitize=address,undefined -fno-sanitize-recover=undefined} -o $O/import-test test/import-test.c koc_import.c koc_game.c -lpthread
gcc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o $O/qr-test test/qr-test.c koc_qr_make.c
[ -n "$KOC_BUILD_ONLY" ] || { python3 "$D/qr-test.py" $O/qr-test; python3 "$D/import-test.py" $O/import-test "$D/../page.html"; }
