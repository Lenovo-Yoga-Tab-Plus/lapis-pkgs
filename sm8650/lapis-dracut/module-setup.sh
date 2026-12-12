#!/usr/bin/bash

# called by dracut
check() {
    return 0
}

install_optional_firmware() {
    local base firmware

    for base in "$@"; do
        for firmware in "$base" "$base.zst" "$base.xz"; do
            [[ -e "$firmware" ]] || continue
            inst "$firmware"
        done
    done
}

# called by dracut
install() {
    # Built-in remoteproc loads both DSP images and their DTBs before
    # the real root is visible. Missing files leave the processors offline.
    local fw=/usr/lib/firmware/qcom/sm8650/lenovo/tb520fu
    local name
    for name in adsp adsp_dtb cdsp cdsp_dtb; do
        inst "$fw/$name.mbn" || return 1
    done
    # GPU and Iris firmware for early display and video initialization.
    install_optional_firmware \
        "/usr/lib/firmware/qcom/gen70900_sqe.fw" \
        "/usr/lib/firmware/qcom/gmu_gen70900.bin" \
        "$fw/gen70900_zap.mbn" "$fw/vpu33_4v.mbn"

    # Plymouth starts before the DRM device exists and settles on the text
    # console. The card appears a few seconds later. This reattaches the
    # spinner to the panel.
    inst /usr/bin/lapis-plymouth-splash
    inst_rules /usr/lib/udev/rules.d/71-lapis-plymouth.rules
}
