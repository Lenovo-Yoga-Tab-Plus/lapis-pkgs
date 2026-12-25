#!/bin/bash
# Build the Fedora packages the Ultramarine image installs.
# qbootctl is not built. Slot changes stay on fastboot set_active.
set -euo pipefail

fetch_url() {
    local url=$1 dest=$2
    local attempt=1 max=6 delay=5
    local -a auth=()
    if [[ $url == https://github.com/* || $url == https://codeload.github.com/* ]] && [[ -n ${GITHUB_TOKEN:-} ]]; then
        auth=(-H "Authorization: Bearer ${GITHUB_TOKEN}")
    fi
    while (( attempt <= max )); do
        rm -f "$dest.partial"
        if curl -fL --retry 0 "${auth[@]}" -o "$dest.partial" "$url" && [[ -s $dest.partial ]]; then
            mv "$dest.partial" "$dest"
            return 0
        fi
        echo "Download failed ($attempt/$max): $url" >&2
        rm -f "$dest.partial"
        if (( attempt == max )); then
            return 1
        fi
        sleep "$delay"
        delay=$((delay * 2))
        attempt=$((attempt + 1))
    done
}

if [ -f /work/config/packages.fedora.txt ] && [ ! -d "$(dirname "${BASH_SOURCE[0]}")/../fedora/specs" ]; then
    ROOT_DIR=/work
else
    ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
fi

CONFIG_DIR="${CONFIG_DIR:-$ROOT_DIR/config}"
if [ ! -f "$CONFIG_DIR/packages.fedora.txt" ] && [ -f /config/packages.fedora.txt ]; then
    CONFIG_DIR=/config
fi

BUILDER_ROOT="$ROOT_DIR"
if [ -d /work/sm8650 ] && [ -d /work/fedora/specs ]; then
    BUILDER_ROOT=/work
fi

REPO_DIR="${OUTPUT_ROOT:-$ROOT_DIR/repo}/ultramarine"
CACHE_DIR="${OUTPUT_ROOT:-$ROOT_DIR/repo}/.fedora-cache"
SPECS_DIR="$BUILDER_ROOT/fedora/specs"
PACKAGES_FILE="${PACKAGES_FILE:-$CONFIG_DIR/packages.fedora.txt}"

if [ ! -f "$PACKAGES_FILE" ]; then
    echo "Missing Fedora package list: $PACKAGES_FILE" >&2
    exit 1
fi
if [ ! -d "$SPECS_DIR" ]; then
    echo "Missing spec directory: $SPECS_DIR" >&2
    exit 1
fi

mkdir -p "$REPO_DIR" "$CACHE_DIR"

current_topdir=""
cleanup_topdir() {
    if [ -n "$current_topdir" ] && [ -d "$current_topdir" ]; then
        rm -rf "$current_topdir"
    fi
}
trap cleanup_topdir EXIT

verify_source_sha256() {
    local src_dir="$1"
    local source_url="$2"
    local dest_file="$3"
    local expected=""

    # Enforce pinned SHA-256 sums from the sibling Arch PKGBUILD when present.
    if [ -f "$src_dir/PKGBUILD" ]; then
        expected="$(bash -c '
            set -e
            url="$1"
            base="${url%%\?*}"
            base="${base##*/}"
            source "$2"
            if [ "${#source[@]}" -gt 0 ] && [ "${#sha256sums[@]}" -gt 0 ]; then
                for i in "${!source[@]}"; do
                    entry="${source[$i]#*::}"
                    entry="${entry%%\?*}"
                    if [ "$entry" = "$url" ] || [ "${entry##*/}" = "$base" ]; then
                        sum="${sha256sums[$i]:-}"
                        if [ -n "$sum" ] && [ "$sum" != "SKIP" ]; then
                            printf "%s\n" "$sum"
                            exit 0
                        fi
                    fi
                done
            fi
        ' _ "$source_url" "$src_dir/PKGBUILD" 2>/dev/null || true)"
    fi

    # qrtr and hexagonrpc PKGBUILDs fetch git and record SKIP. The Fedora
    # specs download commit tarballs, pinned in fedora/SHA256SUMS.
    if [ -z "$expected" ] && [ -f "$BUILDER_ROOT/fedora/SHA256SUMS" ]; then
        local base
        base="$(basename "$dest_file")"
        expected="$(awk -v base="$base" '
            $0 ~ /^[[:space:]]*#/ { next }
            $1 ~ /^[0-9a-fA-F]{64}$/ && $2 == base { print tolower($1); exit }
        ' "$BUILDER_ROOT/fedora/SHA256SUMS")"
    fi

    if [ -z "$expected" ]; then
        case "$(basename "$dest_file")" in
            iio-sensor-proxy-3.9.tar.gz)
                expected="af5edd307dcfa52dc3a242d13b7cc756e90a71640caf332efbad960e21649ae4"
                ;;
        esac
    fi

    if [ -z "$expected" ]; then
        echo "Refusing to use $source_url without a SHA-256 pin" >&2
        exit 1
    fi
    printf '%s  %s\n' "$expected" "$dest_file" | sha256sum -c -
}

source_dir_for() {
    local name="$1"
    case "$name" in
        kernel-lapis)
            printf '%s\n' "$BUILDER_ROOT/sm8650/linux-lapis"
            ;;
        libcamera)
            printf '%s\n' "$BUILDER_ROOT/sm8650/libcamera-lapis"
            ;;
        *)
            if [ -d "$BUILDER_ROOT/sm8650/$name" ]; then
                printf '%s\n' "$BUILDER_ROOT/sm8650/$name"
            elif [ -d "$BUILDER_ROOT/common/$name" ]; then
                printf '%s\n' "$BUILDER_ROOT/common/$name"
            else
                return 1
            fi
            ;;
    esac
}

compute_hash() {
    local pkg_dir="$1"
    local spec="$2"
    python3 - "$pkg_dir" "$spec" <<'PY'
import hashlib
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
spec = pathlib.Path(sys.argv[2])
ignore_dirs = {"src", "pkg", ".git"}
ignore_suffixes = (
    ".pkg.tar",
    ".pkg.tar.gz",
    ".pkg.tar.xz",
    ".pkg.tar.zst",
    ".src.tar",
    ".src.tar.gz",
    ".rpm",
)

digest = hashlib.sha256()
digest.update(spec.read_bytes())
digest.update(b"\0")

for path in sorted(root.rglob("*")):
    rel = path.relative_to(root)
    if any(part in ignore_dirs for part in rel.parts):
        continue
    if path.is_dir():
        continue
    if any(path.name.endswith(suffix) for suffix in ignore_suffixes):
        continue
    digest.update(str(rel).encode())
    digest.update(b"\0")
    digest.update(path.read_bytes())
    digest.update(b"\0")

print(digest.hexdigest())
PY
}

mapfile -t PKGS < <(grep -vE '^[[:space:]]*(#|$)' "$PACKAGES_FILE")

for pkg in "${PKGS[@]}"; do
    if [ -n "${FEDORA_ONLY:-}" ]; then
        case ",${FEDORA_ONLY}," in
            *",${pkg},"*) ;;
            *) continue ;;
        esac
    fi

    spec="$SPECS_DIR/$pkg.spec"
    if [ ! -f "$spec" ]; then
        echo "Missing spec for $pkg: $spec" >&2
        exit 1
    fi
    if ! src_dir="$(source_dir_for "$pkg")"; then
        echo "Missing source directory for $pkg" >&2
        exit 1
    fi

    pkg_hash="$(compute_hash "$src_dir" "$spec")"
    if [ "$pkg" = "lenovo-lapis-firmware" ] && [ -n "${LAPIS_FIRMWARE_ROOT:-}" ] && [ -d "${LAPIS_FIRMWARE_ROOT}" ]; then
        firmware_hash="$(
            find "$LAPIS_FIRMWARE_ROOT" -type f -print0 |
                sort -z |
                xargs -0 sha256sum |
                sha256sum |
                awk '{print $1}'
        )"
        pkg_hash="$(printf '%s %s\n' "$pkg_hash" "$firmware_hash" | sha256sum | awk '{print $1}')"
    fi

    cache_file="$CACHE_DIR/$pkg"
    built=()
    if [ -f "$cache_file" ]; then
        mapfile -t cache_lines < "$cache_file"
        if [ "${#cache_lines[@]}" -gt 1 ] && [ "${cache_lines[0]}" = "$pkg_hash" ]; then
            cache_hit=1
            for package_name in "${cache_lines[@]:1}"; do
                if [ -f "$REPO_DIR/$package_name" ]; then
                    built+=("$REPO_DIR/$package_name")
                else
                    cache_hit=0
                    built=()
                    break
                fi
            done
            if [ "$cache_hit" -eq 1 ]; then
                echo "### Reusing cached build for $pkg"
                case "$pkg" in
                    lzfse|cutefish-toolkit|cutefish-framework|cutefish-ghostty-vt|cutefish-core|cutefish-compositor)
                        dnf -y install --allowerasing --nogpgcheck "${built[@]}"
                        ;;
                esac
                continue
            fi
        fi
    fi

    echo "### Building $pkg"
    topdir="$(mktemp -d)"
    current_topdir="$topdir"
    mkdir -p "$topdir"/{BUILD,BUILDROOT,RPMS,SOURCES,SPECS,SRPMS}

    rpm_defines=(
        --define "_topdir $topdir"
        --define "lapis_sourcedir $src_dir"
        --define "debug_package %{nil}"
        --define "_enable_debug_packages 0"
        --define "source_date_epoch_from_changelog 0"
    )
    # Fetch pinned Git commits declared via "# lapis-git: <url> <40-hex-commit> <prefix>".
    while read -r _marker git_url git_commit git_prefix; do
        [ -n "${git_url:-}" ] || continue
        if [[ ! "$git_commit" =~ ^[0-9a-f]{40}$ ]]; then
            echo "Refusing unpinned git commit '$git_commit' for $pkg" >&2
            exit 1
        fi
        echo "Fetching pinned git commit $git_commit from $git_url"
        git_tmp="$(mktemp -d)"
        git -C "$git_tmp" init -q
        git -C "$git_tmp" fetch --depth 1 "$git_url" "$git_commit"
        git -C "$git_tmp" archive --format=tar --prefix="${git_prefix}/" FETCH_HEAD | gzip -n > "$topdir/SOURCES/${git_prefix}.tar.gz"
        rm -rf "$git_tmp"
    done < <(awk '/^# lapis-git:[[:space:]]+/ { print $1, $3, $4, $5 }' "$spec")

    # rpmbuild does not download Source URLs. qrtr, hexagonrpc, and the
    # kernel tarball need that.
    while read -r source_url; do
        case "$source_url" in
            http://*|https://*) ;;
            *) continue ;;
        esac
        source_name="${source_url%%\?*}"
        source_name="${source_name##*/}"
        echo "Fetching $source_url"
        if [[ $pkg == kernel-lapis ]]; then
            bash "$src_dir/fetch-source" "$topdir/SOURCES" "${OUTPUT_ROOT:-$ROOT_DIR/repo}/kernel-source"
        else
            fetch_url "$source_url" "$topdir/SOURCES/$source_name"
        fi
        verify_source_sha256 "$src_dir" "$source_url" "$topdir/SOURCES/$source_name"
    done < <(rpmspec -P "${rpm_defines[@]}" "$spec" | awk '/^Source[0-9]*:/ { print $2 }')

    rpmbuild -bb "${rpm_defines[@]}" "$spec"

    shopt -s nullglob
    rpms=("$topdir"/RPMS/*/*.rpm)
    shopt -u nullglob
    if [ ${#rpms[@]} -eq 0 ]; then
        echo "No RPMs produced for $pkg" >&2
        exit 1
    fi

    if [ -f "$cache_file" ]; then
        mapfile -t old_lines < "$cache_file"
        for old_name in "${old_lines[@]:1}"; do
            rm -f "$REPO_DIR/$old_name"
        done
    fi

    names=()
    for rpm in "${rpms[@]}"; do
        case "$(basename "$rpm")" in
            *.src.rpm) continue ;;
        esac
        cp -f "$rpm" "$REPO_DIR/"
        names+=("$(basename "$rpm")")
    done
    if [ ${#names[@]} -eq 0 ]; then
        echo "No binary RPMs produced for $pkg" >&2
        exit 1
    fi

    {
        printf '%s\n' "$pkg_hash"
        printf '%s\n' "${names[@]}"
    } > "$cache_file"

    case "$pkg" in
        lzfse|cutefish-toolkit|cutefish-framework|cutefish-ghostty-vt|cutefish-core|cutefish-compositor)
            dnf -y install --allowerasing --nogpgcheck "${rpms[@]}"
            ;;
    esac

    rm -rf "$topdir"
    current_topdir=""
done

echo "RPMs are in $REPO_DIR"
