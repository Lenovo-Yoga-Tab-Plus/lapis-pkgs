#!/usr/bin/env bash
# Check local sources before starting the ARM package builds.
set -euo pipefail
cd "$(dirname "$0")/../sm8650/lapis-utils"
source ./PKGBUILD

if (( ${#source[@]} != ${#sha256sums[@]} )); then
    echo "lapis-utils source and SHA-256 counts differ" >&2
    exit 1
fi

for i in "${!source[@]}"; do
    file=${source[i]}
    digest=${sha256sums[i]}
    if [[ $digest == SKIP && $file != lapis-control ]]; then
        continue
    fi
    printf '%s  %s\n' "$digest" "$file" | sha256sum --check -
done
