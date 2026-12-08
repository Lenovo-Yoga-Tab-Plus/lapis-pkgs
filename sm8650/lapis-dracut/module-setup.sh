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
    # The panel driver is built in and asks for these files before the root
    # filesystem is mounted. Everything else waits until the real root.
    install_optional_firmware \
        "/usr/lib/firmware/qcom/gen70900_sqe.fw" \
        "/usr/lib/firmware/qcom/gmu_gen70900.bin" \
        "/usr/lib/firmware/qcom/sm8650/lenovo/tb520fu/gen70900_zap.mbn"
}
