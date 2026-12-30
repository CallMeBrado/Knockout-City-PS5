# Sourced by the build scripts, inside WSL (PS5Build). Builds in memory (/dev/shm/koc) from clean copies of the
# checkouts beside this file: quicker than D:, no spaces in the path, and no Windows line endings.
APP=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
T=/dev/shm/koc
export GIT_CONFIG_COUNT=2 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0='*' GIT_CONFIG_KEY_1=advice.detachedHead GIT_CONFIG_VALUE_1=false
export PS5_CLANG=${PS5_CLANG:-$(command -v clang-18 || command -v clang-19)}
export CXX=${CXX:-$(command -v clang++-18 || command -v clang++-19)}
export PS5_PAYLOAD_SDK=$T/foundation/.deps/native/ps5-payload-sdk
FOUNDATION_PIN=9c0b994a048521af6fb84c73ded364504fe250e9

fresh_copy() { # name commit: a clean checkout of one of the repositories
    [ "$(git -C "$T/$1" rev-parse HEAD 2>/dev/null)" = "$(git -C "$APP/$1" rev-parse "$2")" ] && return
    rm -rf "${T:?}/$1"; mkdir -p "$T"
    git clone -q --no-hardlinks "$APP/$1" "$T/$1"
    git -C "$T/$1" checkout -q "$(git -C "$APP/$1" rev-parse "$2")"
}
