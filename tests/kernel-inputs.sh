#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../sm8650/linux-lapis"
source ./PKGBUILD
for list in ../../config/packages.{local,fedora}.txt; do
    awk '$1=="lapis-grub-config" {seen=1} $1=="lapis-dracut" && !seen {exit 1}' "$list"
done
for i in "${!source[@]}"; do
    [[ ${source[i]} == https://* ]] && continue
    printf '%s  %s\n' "${sha256sums[i]}" "${source[i]}" | sha256sum -c -
    git apply --numstat < "${source[i]}" > /dev/null
done
