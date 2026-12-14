#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export root
# Relocate absolute paths in the test copy only. No mount or privileges needed.
for helper in sm8650/lapis-{grub-config/lapis-refresh-grub-config,dracut/lapis-refresh-initramfs}; do
    sed -e "s|^boot=/boot|boot=$root/boot|" -e "s|/usr/share/kernel/lenovo-lapis|$root/pkg|g" \
        -e "s|/usr/lib/modules|$root/modules|g" -e "s|/etc/os-release|$root/os-release|" \
        -e "s|/etc/cmdline|$root/cmdline|" -e "s|/proc/cmdline|$root/running|" \
        -e "s|/usr/bin/lapis-refresh-|$root/lapis-refresh-|g" "$helper" > "$root/${helper##*/}"
    chmod +x "$root/${helper##*/}"
done
findmnt() {
    if [[ ${!#} == "$root/boot/efi" ]]; then echo EOSLAPIS
    elif [[ ${!#} == "$root/boot" && -n $LABEL ]]; then echo "$LABEL"
    else return 1; fi
}
systemd-detect-virt() { return 1; }
dracut() { echo "$version" > "${!#}"; return "${error:-0}"; }
install() {
    if [[ ${no_space:-} ]]; then echo "simulated full filesystem" >&2; return 1; fi
    command install "$@"
}
export -f findmnt dracut systemd-detect-virt install
export version LABEL error
mkdir -p "$root/modules/test-lapis" "$root/pkg/boot/dtbs/qcom"
echo test-lapis > "$root/pkg/kernel.release"
dtb=sm8650-lenovo-tb520fu.dtb
for family in fedora eos; do
    for LABEL in boot linuxboot; do
        b=$root/boot
        rm -rf "$b"
        mkdir -p "$b/efi/EFI/"{BOOT,other} "$b/dtbs/qcom"
        echo "ID=$family" > "$root/os-release"
        echo "root=LABEL=$family-lapis reboot=warm boot=LABEL=boot boot=LABEL=stale" > "$root/cmdline"
        echo legacy > "$b/Image"
        echo legacy > "$b/dtbs/qcom/$dtb"
        echo legacy > "$b/initramfs.img"
        echo legacy > "$b/initramfs-linux-lapis.img"
        echo untouched > "$b/efi/EFI/other/grub.cfg"
        esp="$b/efi/EFI/BOOT/grub.cfg"
        echo "menuentry 'EndeavourOS' {" > "$esp"
        : > "$root/running"
        "$root/lapis-refresh-grub-config" --preserve
        cfg="$b/grub2/grub.cfg"
        echo "root=x lapis_set=$family-$(awk 'NR==1 {print $3}' "$cfg")" > "$root/running"
        "$root/lapis-refresh-grub-config" --preserve
        rm "$b/Image" "$b/dtbs/qcom/$dtb"
        for version in one one two; do
            echo "$version" > "$root/pkg/boot/Image"
            echo "$version" > "$root/pkg/boot/dtbs/qcom/$dtb"
            "$root/lapis-refresh-grub-config" --transaction
            grep -q 'previous kernel' "$cfg"
            grep -q "reboot=warm boot=LABEL=$LABEL " "$cfg"
            ! grep -q 'boot=LABEL=stale' "$cfg" || exit 1
            awk -v label="$LABEL" '/search / && $NF != label {exit 1}' "$cfg"
            while read -r path; do
                [[ $(cat "$b/$path") == "$version" || $(cat "$b/$path") == legacy ]]
            done < <(awk '$1 ~ /^(linux|devicetree|initrd)$/ {print $2}' "$cfg")
            [[ $(find "$b/lapis/$family" -mindepth 1 -maxdepth 1 -type d | wc -l) == 2 ]]
            grep -qx untouched "$b/efi/EFI/other/grub.cfg"
            if [[ $family == eos ]]; then cmp "$esp" "$cfg"; else [[ $(wc -l < "$esp") == 1 ]]; fi
        done
        # Reboot into the newest set before the next upgrade.
        echo "root=x lapis_set=$family-$(awk 'NR==1 {print $3}' "$cfg")" > "$root/running"
        version=three
        echo "$version" > "$root/pkg/boot/Image"
        echo "$version" > "$root/pkg/boot/dtbs/qcom/$dtb"
        "$root/lapis-refresh-grub-config" --transaction
        prev=$(awk '/^# lapis-previous-/ {print $3}' "$cfg")
        for file in Image initramfs.img "$dtb"; do
            grep -qx two "$b/lapis/$family/$prev/$file"
        done
        cp "$cfg" "$root/saved"
        if error=42 "$root/lapis-refresh-initramfs"; then exit 1; fi
        if LABEL='' "$root/lapis-refresh-initramfs"; then exit 1; fi
        if LABEL=wrong "$root/lapis-refresh-initramfs"; then exit 1; fi
        echo different > "$root/pkg/boot/Image"
        if no_space=yes "$root/lapis-refresh-initramfs"; then exit 1; fi
        [[ -z $(find "$b/lapis" -name '.new.*') ]]
        cmp "$cfg" "$root/saved"
        echo "passed: $family / $LABEL"
    done
done

# Fedora owns the ESP stubs. Both installers update the same menu on /boot.
findmnt() { if [[ ${!#} == "$root/boot/efi" ]]; then echo FEDORALAPIS; else echo linuxboot; fi; }
export -f findmnt
echo stub > "$esp"
echo ID=fedora > "$root/os-release"
echo root=LABEL=fedora-lapis > "$root/cmdline"
"$root/lapis-refresh-grub-config" --transaction
grep -q '/lapis/eos/' "$cfg"
if grep -q fedora-old "$cfg"; then exit 1; fi
echo changed > "$root/new.dtb"
"$root/lapis-refresh-grub-config" --publish-dtb "$root/new.dtb"
"$root/lapis-refresh-grub-config" --preserve
echo ID=eos > "$root/os-release"
echo root=LABEL=eos-lapis > "$root/cmdline"
"$root/lapis-refresh-grub-config" --transaction
grep -qx stub "$esp"
grep -q 'EndeavourOS (verbose)' "$cfg"
[[ $(awk '$1=="linux" {print $2;exit}' "$cfg") == /lapis/fedora/* ]]
echo ID=fedora > "$root/os-release"
echo root=LABEL=fedora-lapis > "$root/cmdline"
"$root/lapis-refresh-grub-config" --transaction
[[ $(grep -c '^menuentry .*EndeavourOS' "$cfg") == 3 ]]
cp "$cfg" "$root/saved"
echo bad >> "$b/lapis/eos/$(awk '/lapis-current-eos/ {print $3}' "$cfg")/SHA256SUMS"
if "$root/lapis-refresh-grub-config" --transaction; then exit 1; fi
cmp "$cfg" "$root/saved"
