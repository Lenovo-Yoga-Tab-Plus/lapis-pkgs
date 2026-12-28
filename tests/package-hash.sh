#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for pkg in cutefish-tweaks lapis-cutefish-apps; do
    python3 scripts/package-hash.py --stage "common/$pkg" "$tmp/$pkg"
    [[ $(python3 scripts/package-hash.py "common/$pkg") == "$(python3 scripts/package-hash.py "$tmp/$pkg")" ]]
    for src in "$tmp/$pkg/src/"*; do
        for spec in '' "fedora/specs/$pkg.spec"; do
            before=$(python3 scripts/package-hash.py "$tmp/$pkg" ${spec:+"$spec"})
            echo '// edit' >> "$src"
            after=$(python3 scripts/package-hash.py "$tmp/$pkg" ${spec:+"$spec"})
            [[ $before != "$after" ]]
            touch "$tmp/$pkg/output.pkg.tar.zst"
            [[ $after == "$(python3 scripts/package-hash.py "$tmp/$pkg" ${spec:+"$spec"})" ]]
        done
    done
done
