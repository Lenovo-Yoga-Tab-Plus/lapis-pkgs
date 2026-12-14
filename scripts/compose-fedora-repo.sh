#!/bin/bash
set -euo pipefail

if [ -f /work/config/repo.env ] && [ ! -f "$(dirname "${BASH_SOURCE[0]}")/../config/repo.env" ]; then
    ROOT_DIR=/work
else
    ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
fi

CONFIG_FILE="$ROOT_DIR/config/repo.env"
REPO_DIR="$ROOT_DIR/repo/ultramarine"

if [ ! -f "$CONFIG_FILE" ]; then
    echo "Missing config file: $CONFIG_FILE" >&2
    exit 1
fi

# shellcheck disable=SC1090
source "$CONFIG_FILE"

mkdir -p "$REPO_DIR"

shopt -s nullglob
packages=("$REPO_DIR"/*.rpm)
shopt -u nullglob

if [ ${#packages[@]} -eq 0 ]; then
    echo "No RPM packages found under $REPO_DIR" >&2
    exit 1
fi

cat > "$REPO_DIR/lapis-pkgs.repo" <<EOF
[lapis-pkgs]
name=Lapis Packages for the Lenovo Yoga Tab Plus
baseurl=${PAGES_BASE_URL}/repo/ultramarine/
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-lapis
skip_if_unavailable=True
EOF

rm -rf "$REPO_DIR/repodata"
createrepo_c "$REPO_DIR"
echo "Fedora repo: $REPO_DIR"
