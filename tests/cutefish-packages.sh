#!/usr/bin/env bash
# Optional arguments are directories containing upstream Git checkouts.
# With no arguments, only compare the Arch and Fedora recipes.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for recipe in common/*cutefish*/PKGBUILD; do
    bash -n "$recipe"
    (
        source=()
        sha256sums=()
        source "$recipe"
        spec=fedora/specs/$pkgname.spec
        echo "Checking $pkgname"
        [[ ${#source[@]} == ${#sha256sums[@]} ]]
        mapfile -t patches < <(sed -n 's|^ *patch .*srcdir/\(.*\.patch\)"$|\1|p' "$recipe")
        sed -n 's|^patch .*lapis_sourcedir}/\(.*\.patch\)$|\1|p' "$spec" >"$tmp/rpm"
        printf '%s\n' "${patches[@]}" | sed '/^$/d' >"$tmp/arch"
        diff -u "$tmp/arch" "$tmp/rpm"
        if (( ! ${#patches[@]} )); then exit 0; fi
        grep -Fxq "%global commit $_commit" "$spec"
        grep -Eq "^Release:[[:space:]]+$pkgrel[.%]" "$spec"
        for patchname in "${patches[@]}"; do
            [[ -f common/$pkgname/$patchname && " ${source[*]} " == *" $patchname "* ]]
        done
        if (( ! $# )); then exit 0; fi
        checkout=
        for root in "$@"; do
            for candidate in "$root/$pkgname" "$root/${url##*/}"; do
                if git -C "$candidate" cat-file -e "$_commit^{commit}" 2>/dev/null; then
                    checkout=$candidate
                    break 2
                fi
            done
        done
        [[ -n $checkout ]] || { echo "Missing checkout for $pkgname at $_commit" >&2; exit 1; }
        mkdir "$tmp/$pkgname"
        git -C "$checkout" archive "$_commit" | tar -x -C "$tmp/$pkgname"
        for patchname in "${patches[@]}"; do
            patch -s -d "$tmp/$pkgname" -p1 --batch --forward --fuzz=0 <"common/$pkgname/$patchname"
        done
    )
done
