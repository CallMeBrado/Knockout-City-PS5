#!/bin/bash
# Checks the settings menu and draws it: menu.sh OUTPUT_FOLDER
set -e
cd "$(dirname "$0")/.."; O=/dev/shm/koc-menu; rm -rf $O; mkdir -p $O/p
C=$(command -v clang-19 || command -v clang || command -v gcc)
"$C" -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -I. -I../portkit -I../signin -o $O/t test/menu-test.c koc_port.c koc_scrub.c ../portkit/ui.c ../portkit/settings.c -lpthread
$O/t $O/p
cp $O/p/*.raw "$1/"
