#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
(
    cd sm8650/lapis-fingerprint
    source PKGBUILD
    for i in "${!source[@]}"; do
        printf '%s  %s\n' "${sha256sums[i]}" "${source[i]}"
    done | sha256sum --quiet -c -
    if grep -Eq 'pgrep|bin/qtee_supplicant' lapis-fp-*.sh; then exit 1; fi
    grep -qx 'Requires=lapis-qtee.service' 90-lapis-fingerprint.conf
)
bash -n scripts/sign-release.sh
key=$(awk -F= '/^key=/ {print $2}' scripts/sign-release.sh)
[[ $key =~ ^[A-F0-9]{40}$ ]]
gpg --batch --show-keys --with-colons config/lapis.asc | grep -F ":$key:"
grep -qx 'gpgcheck=1' scripts/compose-fedora-repo.sh
grep -qx 'repo_gpgcheck=1' scripts/compose-fedora-repo.sh
