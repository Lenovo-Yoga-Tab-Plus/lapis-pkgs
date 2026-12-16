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

# Run the packaged decoder against a mock type-B input device.
grep -q 'ABS_MT_TOUCH_MAJOR, 0, 255' "$tmp/$driver"
{
    cat <<'C'
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8;
typedef uint32_t u32;
enum { ABS_MT_TOUCH_MAJOR, ABS_MT_PRESSURE };
struct slot { bool active, used; u32 x, y, axes[2]; };
struct input_mt { int num_slots, index; struct slot slots[10]; };
struct input_dev { struct input_mt *mt; };
struct nt36532e {
    struct input_dev *input;
    bool high_res;
    u32 max_x, max_y, max_pressure, touch_frames, touch_contacts, out_of_range;
};
#define min(a,b) ((a) < (b) ? (a) : (b))
#define input_mt_is_active(s) ((s)->active)
#define input_mt_is_used(mt,s) ((s)->used)
#define input_mt_slot(dev,i) ((dev)->mt->index = (i))
#define current(dev) ((dev)->mt->slots[(dev)->mt->index])
#define input_mt_report_slot_state(dev,tool,on) (current(dev).used = current(dev).active = (on))
#define input_report_abs(dev,axis,value) (current(dev).axes[axis] = (value))
#define touchscreen_report_pos(dev,prop,a,b,multi) (current(dev).x=(a), current(dev).y=(b))
#define input_sync(dev) ((void)0)
static void input_mt_sync_frame(struct input_dev *dev)
{
    for (int i = 0; i < dev->mt->num_slots; i++) {
        struct slot *s = &dev->mt->slots[i];
        s->active = s->used;
        s->used = false;
    }
}
C
    sed -n '/^#define NVT_MAX_TOUCHES /p; /^static void nvt_sync_touch(/,/^}/p;
            /^static void nvt_report_touch(/,/^}/p' "$tmp/$driver"
    cat <<'C'
int main(void)
{
    struct input_mt mt = { .num_slots = 10 };
    struct input_dev dev = { &mt };
    struct nt36532e ts = { .input=&dev, .max_x=18400, .max_y=29440, .max_pressure=1000 };
    u8 data[121] = {0};
    for (int mode = 0; mode < 2; mode++) {
        ts.high_res = mode;
        for (int width = 0; width <= 255; width++) {
            for (int i = 0; i < 10; i++) {
                u8 *p = data + 1 + 6*i;
                p[0] = ((10-i)<<3) | (width ? 2 : 1);
                p[1] = 0x12; p[2] = 0x34; p[3] = 0x56;
                p[4] = mode ? 0x78 : width;
                p[5] = mode ? width : 0xff;
            }
            nvt_report_touch(&ts, data);
            for (int i = 0; i < 10; i++) {
                struct slot *s = &mt.slots[i];
                assert(s->active && s->x == (mode ? 0x1234 : 0x125));
                assert(s->y == (mode ? 0x5678 : 0x346));
                assert(s->axes[ABS_MT_TOUCH_MAJOR] == (unsigned)(width ?: 1));
                assert(s->axes[ABS_MT_PRESSURE] == 1000);
            }
        }
        memset(data, 0, sizeof data);
        nvt_report_touch(&ts, data);
        for (int i = 0; i < 10; i++)
            assert(!mt.slots[i].active && !mt.slots[i].axes[0] && !mt.slots[i].axes[1]);
    }
    data[1] = 9;
    data[2] = ts.max_x >> 8; data[3] = ts.max_x;
    data[4] = ts.max_y >> 8; data[5] = ts.max_y;
    nvt_report_touch(&ts, data);
    assert(mt.slots[0].active && mt.slots[0].x == 18399 && mt.slots[0].y == 29439);
    data[3]++;
    nvt_report_touch(&ts, data);
    assert(!mt.slots[0].active && ts.out_of_range == 1);
}
C
} | cc -std=gnu11 -xc - -Wall -Wextra -Werror -o "$tmp/fingers"
"$tmp/fingers"
echo 'Passed finger width, pressure, release and endpoint tests'
