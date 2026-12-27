#!/usr/bin/env bash
# Exercise the panel policy directly from a fully patched Lapis kernel tree.
set -euo pipefail
root=${1:?provide a patched Linux source tree}
panel=$root/drivers/gpu/drm/panel/panel-novatek-nt36532.c
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
{
cat <<'C'
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define IS_ERR_OR_NULL(p) (!(p))
#define dev_warn(...)
#define mod_delayed_work(q, work, delay) (++scheduled)
static int scheduled;
static bool native_vrr;
static const int nt36532_panel_funcs;
struct drm_panel { const int *funcs; };
struct drm_display_mode { int index, hz; };
struct panel_mode { unsigned refresh_b2; };
struct panel_info { struct panel_mode modes[2]; };
static const struct panel_info lapis_tianma_panel_info = { { {0x80}, {0x91} } };
static const struct panel_info other_panel = { { {0x80}, {0x91} } };
struct nt36532 {
    struct drm_panel panel;
    const struct panel_info *panel_info;
    bool pen_present, avr_fault;
};
#define to_nt36532(p) ((struct nt36532 *)(p))
#define drm_mode_vrefresh(m) ((m)->hz)
#define nt36532_find_mode(ctx, m) ((m)->index)
C
sed -n '/^static bool lapis_avr_allowed(/,/^}/p; /^unsigned int nt36532_vrr_min_fps(/,/^}/p; /^void nt36532_touch_watchdog(/,/^}/p' "$panel"
cat <<'C'
int main(void)
{
    struct nt36532 ctx = { .panel = {&nt36532_panel_funcs}, .panel_info = &lapis_tianma_panel_info };
    struct drm_panel *p = &ctx.panel;
    struct drm_display_mode mode = {0,144};
    assert(!nt36532_vrr_min_fps(p, &mode));
    nt36532_touch_watchdog(p);
    assert(!ctx.avr_fault && !scheduled);
    native_vrr = true;
    assert(nt36532_vrr_min_fps(p, &mode) == 120);
    ctx.pen_present = true;
    assert(!nt36532_vrr_min_fps(p, &mode));
    ctx.pen_present = false;
    for (int index=-1; index<=1; index++)
        for (int hz=30; hz<=150; hz++) {
            struct drm_display_mode test = {index, hz};
            assert(nt36532_vrr_min_fps(p, &test) == (index == 0 && hz == 144 ? 120u : 0u));
        }
    ctx.panel_info = &other_panel;
    assert(!nt36532_vrr_min_fps(p, &mode));
    ctx.panel_info = &lapis_tianma_panel_info;
    nt36532_touch_watchdog(p);
    nt36532_touch_watchdog(p);
    assert(ctx.avr_fault && scheduled == 1);
    assert(!nt36532_vrr_min_fps(p, &mode));
    assert(!nt36532_vrr_min_fps(NULL, &mode));
    assert(!nt36532_vrr_min_fps(p, NULL));
}
C
} >"$tmp/test.c"
cc -std=c11 -Wall -Werror "$tmp/test.c" -o "$tmp/test"
"$tmp/test"
