#!/usr/bin/env bash
# Pass a patched kernel source directory. Run the real functions against
# deterministic PM and DSP stand-ins without attaching USB or audio devices.
set -euo pipefail
root=${1:?provide a patched Linux source tree}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
{
cat <<'C'
#include <assert.h>
#include <stddef.h>
#include <stdbool.h>
#include <errno.h>
#include <limits.h>
#define dev_err(...)
#define dev_info(...)
#define dev_err_ratelimited(...)
#define dev_dbg(...)
#define dev_warn(...)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define guard(t) (void)
#define container_of(ptr, type, field) ((type *)((char *)(ptr)-offsetof(type, field)))
enum usb_role { USB_ROLE_NONE, USB_ROLE_HOST, USB_ROLE_DEVICE };
struct work_struct { int queued; };
struct dwc3 { int unused; };
struct dwc3_qcom {
    struct dwc3 dwc;
    struct work_struct role_work;
    enum usb_role current_role, requested_role;
    int pipe_clk_lock, num_ports;
    struct { int usb2_speed; } ports[1];
    bool is_suspended;
};
#define to_dwc3_qcom(ptr) container_of(ptr, struct dwc3_qcom, dwc)
static int active, resume_error, writes, gated;
static bool vbus, lapis, l2, host;
#define pm_runtime_get_if_active(dev) active
#define pm_runtime_resume_and_get(dev) resume_error
#define pm_runtime_put_autosuspend(dev) ((void)0)
#define queue_work(wq, work) ((work)->queued = 1)
#define dwc3_qcom_update_pipe_clk(q) ((void)0)
#define dwc3_qcom_vbus_override_enable(q, on) (writes++, vbus = (on))
#define dwc3_qcom_hsphy_in_l2(q) l2
#define dwc3_qcom_is_host(q) host
#define of_machine_is_compatible(name) lapis
#define clk_bulk_disable_unprepare(n, clocks) gated++
#define dwc3_qcom_interconnect_disable(q) 0
#define dwc3_qcom_read_usb2_speed(q, i) 0
#define dwc3_qcom_enable_interrupts(q) ((void)0)
struct apm_module_param_data { unsigned module_instance_id, param_id, param_size, error_code; };
struct firmware { size_t size; const unsigned char *data; };
struct q6apm_graph { int unused; };
static struct firmware blob;
static int responses[2], calls;
#define firmware_request_nowarn(out, name, dev) (*(out) = &blob, 0)
#define request_firmware(out, name, dev) (-ENOENT)
#define mutex_lock(m)
#define mutex_unlock(m) ((void)0)
#define release_firmware(fw)
#define ALIGN(n, a) (((n)+(a)-1) & ~((size_t)(a)-1))
#define q6apm_graph_has_module_iid(g, id) ((id) == 7)
#define q6apm_send_caihong_aw_calibration_record(g, data, len) responses[calls++]
C
sed -n '/^static void dwc3_qcom_apply_role(/,/^}/p
        /^static void dwc3_qcom_role_work(/,/^}/p
        /^static void dwc3_qcom_set_role_notifier(/,/^}/p
        /^static int dwc3_qcom_suspend(/,/^}/p' "$root/drivers/usb/dwc3/dwc3-qcom.c"
sed -n '/^static int q6apm_graph_load_caihong_aw_calibration(/,/^}/p' "$root/sound/soc/qcom/qdsp6/q6apm.c"
cat <<'C'
int main(void)
{
    struct dwc3_qcom q = { .current_role = USB_ROLE_DEVICE };
    struct apm_module_param_data records[2] = {0};
    vbus = true;
    dwc3_qcom_set_role_notifier(&q.dwc, USB_ROLE_HOST);
    assert(q.role_work.queued && q.current_role == USB_ROLE_DEVICE && !writes);
    dwc3_qcom_role_work(&q.role_work);
    assert(!vbus && writes == 1 && q.current_role == USB_ROLE_HOST);
    dwc3_qcom_set_role_notifier(&q.dwc, USB_ROLE_DEVICE);
    active = 1;
    dwc3_qcom_set_role_notifier(&q.dwc, USB_ROLE_HOST);
    dwc3_qcom_role_work(&q.role_work);
    assert(!vbus && writes == 1);
    dwc3_qcom_set_role_notifier(&q.dwc, USB_ROLE_DEVICE);
    assert(vbus && writes == 2);
    lapis = true;
    assert(!dwc3_qcom_suspend(&q, true, true) && !gated && !q.is_suspended);
    host = true;
    assert(dwc3_qcom_suspend(&q, true, true) == -EBUSY && !gated);
    l2 = true;
    assert(!dwc3_qcom_suspend(&q, true, true) && gated == 1);
    q.is_suspended = l2 = lapis = false;
    assert(!dwc3_qcom_suspend(&q, true, true) && gated == 2);
    blob = (struct firmware){sizeof records, (const unsigned char *)records};
    assert(!q6apm_graph_load_caihong_aw_calibration(NULL) && !calls);
    records[0].module_instance_id = records[1].module_instance_id = 7;
    responses[0] = -ETIMEDOUT;
    responses[1] = -EIO;
    assert(q6apm_graph_load_caihong_aw_calibration(NULL) == -ETIMEDOUT && calls == 2);
    calls = responses[1] = 0;
    assert(!q6apm_graph_load_caihong_aw_calibration(NULL) && calls == 2);
    blob.size = 1;
    assert(q6apm_graph_load_caihong_aw_calibration(NULL) == -EINVAL);
}
C
} > "$tmp/test.c"
cc -std=gnu11 -Werror=implicit-function-declaration "$tmp/test.c" -o "$tmp/test"
"$tmp/test"
