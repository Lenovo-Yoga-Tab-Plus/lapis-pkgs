#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
script=$PWD/scripts/release-files.py
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
mkdir -p config build-output/{repo/.build-cache,ultramarine,.fedora-cache}
echo '{}' > build-output/mirrors.json
touch config/packages.upstream.txt
for kind in local fedora; do
    dir=repo cache=repo/.build-cache ext=pkg.tar.zst
    if [[ $kind == fedora ]]; then dir=ultramarine cache=.fedora-cache ext=rpm; fi
    echo keep > "config/packages.$kind.txt"
    for pkg in keep retired; do
        printf 'hash\n%s\n' "$pkg.$ext" > "build-output/$cache/$pkg"
        echo data > "build-output/$dir/$pkg.$ext"
    done
    python3 "$script" stage "$kind"
    [[ ! -e repo/$dir/retired.$ext ]]
    python3 "$script" verify "$kind"
    file="repo/$dir/keep.$ext"
    for fault in extra tampered missing; do
        case $fault in
            extra) cp "$file" "repo/$dir/extra.$ext" ;;
            tampered) rm "repo/$dir/extra.$ext"; echo changed > "$file" ;;
            missing) rm "$file" ;;
        esac
        if python3 "$script" verify "$kind" 2>/dev/null; then exit 1; fi
    done
done
