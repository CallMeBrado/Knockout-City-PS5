#!/bin/bash
# The secure client's tests, in WSL: bash signin/test/run-net.sh
set -e
D="$(cd "$(dirname "$0")" && pwd)"; O=/dev/shm/koc-test; mkdir -p $O
gcc -std=c11 -D_GNU_SOURCE -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -o $O/net-test "$D/net-test.c" "$D/host.c" "$D/../koc_net.c" "$D/../koc_api.c" -ldl
ASAN_OPTIONS=detect_leaks=0 python3 "$D/net-test.py" $O/net-test
