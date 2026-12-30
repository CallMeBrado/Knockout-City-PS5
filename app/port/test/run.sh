#!/bin/bash
# The report filter's checks, and with logs named, what it would send of them.
cd "$(dirname "$0")/.." && C=$(command -v clang-19 || command -v clang || command -v gcc || command -v cc) && "$C" -Wall -Wextra -o /tmp/koc-scrub test/scrub-test.c koc_scrub.c && /tmp/koc-scrub "$@"
