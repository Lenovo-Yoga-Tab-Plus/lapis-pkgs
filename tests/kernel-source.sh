#!/usr/bin/env bash
# Reproduce rate limiting, empty snapshots and a stale cache without network access.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp sm8650/linux-lapis/fetch-source "$tmp/"
cd "$tmp"
mkdir bin cache
git init -q upstream
echo test > upstream/Makefile
git -C upstream add Makefile
git -C upstream -c user.name=Test -c user.email=test@example.org commit -qm fixture
git -C upstream -c user.name=Test -c user.email=test@example.org tag -am fixture v1.0
git -C upstream archive --prefix=linux-1.0/ HEAD | gzip -n -6 > expected
cat >PKGBUILD <<PKG
_tag=1.0
_commit=$(git -C upstream rev-parse HEAD)
source=(https://github.com/torvalds/linux/archive/refs/tags/v1.0.tar.gz)
sha256sums=($(sha256sum expected | cut -d' ' -f1))
PKG
cat >bin/curl <<'MOCK'
#!/usr/bin/env bash
echo "${!#}" >> "$LOG"
case ${!#} in
    https://codeload.github.com/*) echo 'HTTP 429' >&2; exit 22 ;;
    *) while [[ $1 != -o ]]; do shift; done; : > "$2" ;;
esac
MOCK
chmod +x bin/curl
export PATH="$PWD/bin:$PATH" LOG="$PWD/log"
export GIT_CONFIG_GLOBAL="$PWD/config" GIT_CONFIG_NOSYSTEM=1 GIT_ALLOW_PROTOCOL=file
git config --global url."file://$PWD/upstream".insteadOf https://github.com/torvalds/linux.git
git config --global --add url."file://$PWD/upstream".insteadOf https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git
echo corrupt > cache/v1.0.tar.gz
bash fetch-source staged cache
cmp expected staged/v1.0.tar.gz
bash fetch-source other staged
cmp expected other/v1.0.tar.gz
[[ $(wc -l < log) == 2 ]]
sed -i 's/^_commit=.*/_commit=invalid/' PKGBUILD
if bash fetch-source rejected; then exit 1; fi
[[ ! -e rejected/v1.0.tar.gz ]]
