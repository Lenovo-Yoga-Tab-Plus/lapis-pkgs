#!/bin/bash
# Run only after both builders finish. Never pass the key to package builds.
set -euo pipefail
cd "$(dirname "$0")/.."
source config/repo.env
python3 scripts/release-files.py verify local
python3 scripts/release-files.py verify fedora
rm repo/{repo,ultramarine}/release-packages.json
key=E8C73999696CF46270F0D0FFCB5F57315C476DE6
export GNUPGHOME
GNUPGHOME=$(mktemp -d)
trap 'gpgconf --kill gpg-agent || :; rm -rf "$GNUPGHOME"' EXIT
printf '%s\n' "${LAPIS_SIGNING_KEY:?missing release key}" | gpg --batch --import
unset LAPIS_SIGNING_KEY
gpg --batch --list-secret-keys "$key" >/dev/null
gpg --batch --show-keys --with-colons config/lapis.asc | grep -F ":$key:"
sign() {
    gpg --batch --yes --local-user "$key" --detach-sign "$1"
    gpg --batch --verify "$1.sig" "$1"
}
shopt -s nullglob
archives=(repo/repo/*.pkg.tar.{zst,xz})
rpms=(repo/ultramarine/*.rpm)
(( ${#archives[@]} && ${#rpms[@]} ))
for file in "${archives[@]}"; do sign "$file"; done
for kind in db files; do
    file=repo/repo/$REPO_NAME.$kind
    # Actions artifacts can lose the short-name symlinks.
    cp -f --remove-destination "$file.tar.gz" "$file.tmp"
    mv -fT "$file.tmp" "$file"
    sign "$file"
    cp "$file.sig" "$file.tar.gz.sig"
done
rpm --dbpath "$GNUPGHOME/rpmdb" --import config/lapis.asc
for file in "${rpms[@]}"; do
    rpmsign --define "_openpgp_sign_id $key" --define "_gpg_name $key" --addsign "$file"
    rpmkeys --dbpath "$GNUPGHOME/rpmdb" --define "_pkgverify_level signature" --checksig "$file"
done
# Signing changes the RPM hashes, so metadata must be regenerated afterwards.
bash scripts/compose-fedora-repo.sh
metadata=repo/ultramarine/repodata/repomd.xml
gpg --batch --yes --armor --local-user "$key" --detach-sign "$metadata"
gpg --batch --verify "$metadata.asc" "$metadata"
cp config/lapis.asc repo/ultramarine/RPM-GPG-KEY-lapis
cp config/lapis.asc repo/repo/lapis.asc
