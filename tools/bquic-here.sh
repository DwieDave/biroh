#!/bin/sh
# Copies bquic into this checkout, at the commit that package.lock names, and has the packages here use that copy. For Linux
# on arm64, where its OpenSSL has to be built first, or to change bquic:
#     tools/bquic-here.sh && pkg/bquic/native/native.sh && blood test
# It changes manifests and package.lock. Needs git and Blood.
set -eu
cd "$(dirname "$0")/.."
[ ! -e pkg/bquic ] || { echo "pkg/bquic is there already" >&2; exit 1; }
url=https://github.com/DwieDave/bquic.git
commit=$(grep -A3 "url: \"$url\"" package.lock | sed -n 's/.*commit: "\([0-9a-f]\{40\}\)".*/\1/p' | sort -u)
[ ${#commit} = 40 ] || { echo "package.lock names no commit of bquic, or several" >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/bquic-here.XXXXXX")
trap 'rm -rf "$work"' EXIT
git clone -q --no-checkout "$url" "$work/bquic"
git -C "$work/bquic" archive "$commit" pkg/bquic | tar -x
for manifest in pkg/iroh/live/package.blood pkg/iroh/speed/package.blood; do
    sed "s#source: \.Git { url: \"$url\"[^}]*}, ##" "$manifest" > "$work/new"
    cat "$work/new" > "$manifest"
done
sed 's#members: \[#members: ["pkg/bquic", "pkg/bquic/live", "pkg/bquic/native", "pkg/bquic/recovery", "pkg/bquic/wire", #' workspace.blood > "$work/new"
cat "$work/new" > workspace.blood
blood pkg lock
