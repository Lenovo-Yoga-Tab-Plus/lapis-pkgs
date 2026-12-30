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
    bool pen_present, avr_fault, prepared, avr_fault_reported;
    int avr_retries;
    bool *connector;
};
#define to_nt36532(p) ((struct nt36532 *)(p))
#define drm_mode_vrefresh(m) ((m)->hz)
#define nt36532_find_mode(ctx, m) ((m)->index)
C
sed -n "/^static bool native_vrr = true;/p" "$panel"
sed -n '/^static bool lapis_avr_allowed(/,/^}/p; /^unsigned int nt36532_vrr_min_fps(/,/^}/p; /^void nt36532_touch_watchdog(/,/^}/p' "$panel"
cat <<'C'
struct work_struct { struct nt36532 *ctx; };
static int attempts, hotplugs, delay_ms;
#define container_of(w, type, field) ((w)->ctx)
#define mutex_lock(l)
#define mutex_unlock(l)
#define dev_err(...)
#define nt36532_kick_modeset(ctx) (++attempts, -1)
#define drm_connector_set_vrr_capable_property(c, v) (*(c) = (v))
#define drm_kms_helper_connector_hotplug_event(c) (++hotplugs)
#define msecs_to_jiffies(ms) (ms)
#define queue_delayed_work(q, w, ms) (delay_ms = (ms), ++scheduled)
C
sed -n '/^static void nt36532_pen_work(/,/^}/p' "$panel"
echo 'static void wake(struct nt36532 *ctx) {'
sed -n '/ctx->prepared = true;/,/ctx->programmed_index = nt36532_target_index(ctx);/{ /ctx->programmed_index/!p; }' "$panel"
cat <<'C'
}
int main(void)
{
    struct nt36532 ctx = { .panel = {&nt36532_panel_funcs}, .panel_info = &lapis_tianma_panel_info };
    struct drm_panel *p = &ctx.panel;
    struct drm_display_mode mode = {0,144};
    assert(native_vrr);
    native_vrr = false;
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
    // A blank races the watchdog. The surviving connector still advertises VRR.
    bool capable = true;
    ctx.connector = &capable;
    struct work_struct work = { &ctx };
    nt36532_pen_work(&work);
    assert(capable && !attempts);
    wake(&ctx);
    assert(scheduled == 2);
    for (int i = 1; i <= 4; i++) {
        nt36532_pen_work(&work);
        assert(!capable && hotplugs == 1 && attempts == i);
        assert(delay_ms == (i < 4 ? i : 3) * 100);
    }
    assert(scheduled == 5 && ctx.avr_retries == 3);
    wake(&ctx);
    assert(!ctx.avr_retries && scheduled == 6);
    assert(!nt36532_vrr_min_fps(NULL, &mode));
    assert(!nt36532_vrr_min_fps(p, NULL));
}
C
} >"$tmp/test.c"
cc -std=c11 -Wall -Werror "$tmp/test.c" -o "$tmp/test"
"$tmp/test"
