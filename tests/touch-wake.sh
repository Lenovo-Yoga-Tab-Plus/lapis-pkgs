#!/usr/bin/env bash
# Exercise the packaged driver's packet checks without requiring a running tablet.
set -euo pipefail
cd "$(dirname "$0")/../sm8650/linux-lapis"
source ./PKGBUILD
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
driver=drivers/input/touchscreen/nt36532e.c
# The Lapis patch creates this file from scratch. Apply subsequent edits too.
for part in "${source[@]}"; do
    [[ $part == *.patch ]] || continue
    awk -v file="b/$driver" '/^diff / {copy=($NF==file)} copy' "$part" > "$tmp/part"
    if [[ -s $tmp/part ]]; then
        patch -s -d "$tmp" -Np1 --fuzz=0 < "$tmp/part"
    fi
done
{
    echo '#include <stdbool.h>
#include <assert.h>
typedef unsigned char u8;'
    sed -n '/^#define NVT_POINT_CSUM_INDEX /p; /^#define NVT_DOUBLE_TAP /p;
            /^static bool nvt_point_checksum(/,/^}/p;
            /^static bool nvt_is_double_tap(/,/^}/p' "$tmp/$driver"
    cat <<'C'
int main(void)
{
    u8 data[66] = {0};

    for (int id = 0; id < 32; id++) {
        for (int page = 0; page < 4; page++) {
            for (int code = 0; code < 256; code++) {
                data[1] = id << 3;
                data[2] = page;
                data[3] = code;
                data[65] = -(data[1] + page + code);
                bool tap = id == 15 || (id == 30 && page == 1 && code == 15);
                assert(nvt_is_double_tap(data) == tap);
                data[65] ^= 1;
                assert(!nvt_is_double_tap(data));
            }
        }
    }
}
C
} | cc -std=c11 -xc - -Wall -Wextra -Werror -o "$tmp/packets"
"$tmp/packets"
echo 'Passed 65,536 direct, extended and corrupt gesture packet cases'
