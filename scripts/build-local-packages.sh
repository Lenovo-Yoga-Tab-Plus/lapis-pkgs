#!/bin/bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEFAULT_LOCAL_BUILDER_ROOT="$ROOT_DIR"
if [ -d /work/common ] || [ -d /work/sm8650 ]; then
    DEFAULT_LOCAL_BUILDER_ROOT="/work"
fi
LOCAL_BUILDER_ROOT="${LOCAL_BUILDER_ROOT:-$DEFAULT_LOCAL_BUILDER_ROOT}"
SOURCE_ROOT="${SOURCE_ROOT:-/src/endeavouros-lapis}"
FALLBACK_BUILDER_ROOT="$SOURCE_ROOT/lapis-endeavouros-builder"
CONFIG_DIR="${CONFIG_DIR:-/config}"
OUTPUT_ROOT="${OUTPUT_ROOT:-/repo}"
REPO_SUBDIR="${REPO_SUBDIR:-repo}"
REPO_DIR="$OUTPUT_ROOT/$REPO_SUBDIR"
CACHE_DIR="$REPO_DIR/.build-cache"
MAKEPKG_USER="${MAKEPKG_USER:-builder}"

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

prefetch_pkg_sources() {
    local pkg_dir=$1
    (
        cd "$pkg_dir"
        # shellcheck disable=SC1091
        source ./PKGBUILD
        local i url name
        for i in "${!source[@]}"; do
            url=${source[$i]}
            name=
            if [[ $url == *::* ]]; then
                name=${url%%::*}
                url=${url#*::}
            fi
            case $url in
                http://*|https://*) ;;
                *) continue ;;
            esac
            if [[ -z $name ]]; then
                name=${url%%\?*}
                name=${name##*/}
            fi
            if [[ ${pkgbase:-} == linux-lapis && $i == 0 ]]; then
                bash "$pkg_dir/fetch-source" "$pkg_dir" "$OUTPUT_ROOT/kernel-source"
                continue
            fi
            if [[ -s $name ]]; then
                continue
            fi
            echo "Fetching $url"
            fetch_url "$url" "$pkg_dir/$name"
        done
    )
}

if [ -d "$LOCAL_BUILDER_ROOT/common" ] || [ -d "$LOCAL_BUILDER_ROOT/sm8650" ]; then
    BUILDER_ROOT="$LOCAL_BUILDER_ROOT"
elif [ -d "$FALLBACK_BUILDER_ROOT/common" ] || [ -d "$FALLBACK_BUILDER_ROOT/sm8650" ]; then
    BUILDER_ROOT="$FALLBACK_BUILDER_ROOT"
else
    echo "Missing package sources under $LOCAL_BUILDER_ROOT/{common,sm8650} and $FALLBACK_BUILDER_ROOT/{common,sm8650}" >&2
    exit 1
fi

if [ ! -f "$CONFIG_DIR/packages.local.txt" ]; then
    echo "Missing local package list: $CONFIG_DIR/packages.local.txt" >&2
    exit 1
fi

mkdir -p "$REPO_DIR"
mkdir -p "$CACHE_DIR"
chown -R "$MAKEPKG_USER:$MAKEPKG_USER" "$REPO_DIR"

compute_pkg_source_hash() {
    local pkg_dir="$1"

    python - "$pkg_dir" <<'PY'
import hashlib
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
ignore_dirs = {"src", "pkg", ".git"}
ignore_suffixes = (
    ".pkg.tar",
    ".pkg.tar.gz",
    ".pkg.tar.xz",
    ".pkg.tar.zst",
    ".src.tar",
    ".src.tar.gz",
    ".src.tar.xz",
    ".src.tar.zst",
)

digest = hashlib.sha256()

for path in sorted(root.rglob("*")):
    rel = path.relative_to(root)

    if any(part in ignore_dirs for part in rel.parts):
        continue
    if path.is_dir():
        continue
    if any(path.name.endswith(suffix) for suffix in ignore_suffixes):
        continue

    digest.update(str(rel).encode("utf-8"))
    digest.update(b"\0")
    digest.update(path.read_bytes())
    digest.update(b"\0")

print(digest.hexdigest())
PY
}

collect_pkg_dependencies() {
    local pkg_dir="$1"

    env -i HOME="$HOME" bash --noprofile --norc -c '
        set -e
        source "$1"
        printf "%s\n" "${depends[@]-}" "${makedepends[@]-}"
    ' _ "$pkg_dir/PKGBUILD" | awk 'NF' | sort -u
}

find_local_dependency_archives() {
    local package_name="$1"

    shopt -s nullglob
    local matches=("$REPO_DIR"/"${package_name}"-*.pkg.tar.zst "$REPO_DIR"/"${package_name}"-*.pkg.tar.xz)
    shopt -u nullglob

    if [ ${#matches[@]} -eq 0 ]; then
        return 1
    fi

    printf '%s\n' "${matches[@]}" | xargs -r ls -1t | head -n1
}

install_remote_dependencies() {
    local attempt

    # The sync at the start of the job goes stale while the kernel compiles.
    # Arch Linux ARM then deletes the file the old database still names.
    for attempt in 1 2; do
        pacman -Sy --noconfirm --disable-sandbox
        if pacman -S --needed --noconfirm --disable-sandbox "$@"; then
            return 0
        fi
        echo "Remote dependency install failed (attempt ${attempt}). Refreshing the databases and retrying." >&2
        if [ "$attempt" -eq 1 ]; then
            sleep 5
        fi
    done
    return 1
}

mapfile -t PKGS < <(grep -vE '^[[:space:]]*(#|$)' "$CONFIG_DIR/packages.local.txt")

# The builder image caches its sync databases, so upgrade once before the
# first compile. Each later install refreshes again; a package can be
# replaced while the kernel is building.
echo "### Refreshing package databases"
pacman -Syu --needed --noconfirm --disable-sandbox

for pkg in "${PKGS[@]}"; do
    if [ -d "$BUILDER_ROOT/common/$pkg" ]; then
        pkg_dir="$BUILDER_ROOT/common/$pkg"
    elif [ -d "$BUILDER_ROOT/sm8650/$pkg" ]; then
        pkg_dir="$BUILDER_ROOT/sm8650/$pkg"
    else
        echo "Missing PKGBUILD directory for $pkg in common/ or sm8650/" >&2
        exit 1
    fi
    cache_file="$CACHE_DIR/$pkg"

    pkg_source_hash="$(compute_pkg_source_hash "$pkg_dir")"
    # lenovo-lapis-firmware copies LAPIS_FIRMWARE_ROOT, which lives outside
    # the package directory. A new blob has to miss this cache.
    if [ "$pkg" = "lenovo-lapis-firmware" ] && [ -n "${LAPIS_FIRMWARE_ROOT:-}" ] && [ -d "$LAPIS_FIRMWARE_ROOT" ]; then
        firmware_hash="$(
            find "$LAPIS_FIRMWARE_ROOT" -type f -print0 |
                sort -z |
                xargs -0 sha256sum |
                sha256sum |
                awk '{print $1}'
        )"
        pkg_source_hash="$(printf '%s %s\n' "$pkg_source_hash" "$firmware_hash" | sha256sum | awk '{print $1}')"
    fi
    built_packages=()

    if [ -f "$cache_file" ]; then
        mapfile -t cache_lines < "$cache_file"
        if [ "${#cache_lines[@]}" -gt 1 ] && [ "${cache_lines[0]}" = "$pkg_source_hash" ]; then
            cache_hit=1
            for package_name in "${cache_lines[@]:1}"; do
                if [ -f "$REPO_DIR/$package_name" ]; then
                    built_packages+=("$REPO_DIR/$package_name")
                else
                    cache_hit=0
                    built_packages=()
                    break
                fi
            done
            if [ "$cache_hit" -eq 1 ] && [ ${#built_packages[@]} -gt 0 ]; then
                echo "### Reusing cached build for $pkg"
            fi
        fi
    fi

    if [ ${#built_packages[@]} -eq 0 ]; then
        echo "### Building $pkg"
        chown -R "$MAKEPKG_USER:$MAKEPKG_USER" "$pkg_dir"
        mapfile -t pkg_dependencies < <(collect_pkg_dependencies "$pkg_dir")
        if [ ${#pkg_dependencies[@]} -gt 0 ]; then
            remote_dependencies=()
            local_dependency_archives=()

            for dependency in "${pkg_dependencies[@]}"; do
                # linux-firmware* is a runtime dependency of the image, not of
                # this build. Installing it here pulls in the whole split
                # firmware set and is what fails the runner.
                case "$dependency" in
                    linux-firmware|linux-firmware-*)
                        continue
                        ;;
                esac
                if printf '%s\n' "${PKGS[@]}" | grep -Fxq "$dependency"; then
                    if local_archive="$(find_local_dependency_archives "$dependency")"; then
                        local_dependency_archives+=("$local_archive")
                    else
                        echo "Missing local dependency package for $dependency in $REPO_DIR" >&2
                        exit 1
                    fi
                else
                    remote_dependencies+=("$dependency")
                fi
            done

            if [ ${#remote_dependencies[@]} -gt 0 ]; then
                mapfile -t unsatisfied < <(pacman -T "${remote_dependencies[@]}" 2>/dev/null || true)
                if [ ${#unsatisfied[@]} -gt 0 ] && [ -n "${unsatisfied[0]}" ]; then
                    install_remote_dependencies "${unsatisfied[@]}"
                fi
            fi

            if [ ${#local_dependency_archives[@]} -gt 0 ]; then
                pacman -U --noconfirm --ask=4 "${local_dependency_archives[@]}"
            fi
        fi
        prefetch_pkg_sources "$pkg_dir"
        chown -R "$MAKEPKG_USER:$MAKEPKG_USER" "$pkg_dir"
        su "$MAKEPKG_USER" -c "cd '$pkg_dir' && rm -f ./*.pkg.tar.* ./*.src.tar.* && makepkg --nodeps --noconfirm --nocheck"

        shopt -s nullglob
        for package_path in "$pkg_dir"/*.pkg.tar.zst "$pkg_dir"/*.pkg.tar.xz; do
            case "$(basename "$package_path")" in
                *-debug-*.pkg.tar.*|*-headers-*.pkg.tar.*) ;;
                *) built_packages+=("$package_path") ;;
            esac
        done
        shopt -u nullglob

        if [ ${#built_packages[@]} -eq 0 ]; then
            echo "No package archives were produced for $pkg" >&2
            exit 1
        fi

        if [ -f "$cache_file" ]; then
            mapfile -t old_cache_lines < "$cache_file"
            for old_package_name in "${old_cache_lines[@]:1}"; do
                rm -f "$REPO_DIR/$old_package_name"
            done
        fi

        cp -f "${built_packages[@]}" "$REPO_DIR/"

        repo_packages=()
        for package_path in "${built_packages[@]}"; do
            repo_packages+=("$REPO_DIR/$(basename "$package_path")")
        done
        built_packages=("${repo_packages[@]}")

        {
            printf '%s\n' "$pkg_source_hash"
            for package_path in "${built_packages[@]}"; do
                basename "$package_path"
            done
        } > "$cache_file"
    fi

    install_packages=()
    for package_path in "${built_packages[@]}"; do
        case "$(basename "$package_path")" in
            *-debug-*.pkg.tar.*|*-headers-*.pkg.tar.*) ;;
            *) install_packages+=("$package_path") ;;
        esac
    done

    # Keep the builder container lean: do not install the kernel package there,
    # and skip the meta package because it depends on linux-lapis being installed.
    case "$pkg" in
        linux-lapis|lapis-metapkg|cutefish-desktop)
            ;;
        *)
            if [ ${#install_packages[@]} -gt 0 ]; then
                pacman -U --noconfirm --ask=4 "${install_packages[@]}"
            fi
            ;;
    esac
done
