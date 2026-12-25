#!/bin/sh
# CI's steps for macOS, on your own Mac with Apple silicon, for when GitHub has none free. One of them is stricter: the C
# libraries, built anew in an empty folder, have to be the committed ones to the byte. That needs the compiler and SDK that
# vendor/quic/README.md names. Takes some minutes, needs Blood 0.0.23 and Rust, and changes nothing that is committed.
#     tools/check-macos.sh
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -sm)" = "Darwin arm64" ] || { echo "only for macOS on Apple silicon" >&2; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "there are changes that are not committed" >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/check-macos.XXXXXX")
trap 'rm -rf "$work"' EXIT
step() { echo; echo "== $*"; "$@"; }

echo "commit $(git rev-parse HEAD), macOS $(sw_vers -productVersion), SDK $(xcrun --show-sdk-version)"
clang -v 2>&1 | head -1
blood --version

echo; echo "== the C libraries"
hashes=$(grep -E '^[0-9a-f]{64}  lib' vendor/quic/README.md)
(cd vendor/quic/native/macos/lib && echo "$hashes" | shasum -a 256 -c)
cp vendor/quic/native.sh vendor/quic/ngtcp2.patch "$work"
"$work/native.sh"
diff -r "$work/native/macos" vendor/quic/native/macos
echo "built anew: the same bytes as those in the repository"

step cargo build --release --locked --manifest-path pkg/iroh/interop/Cargo.toml
step blood pkg fetch
step blood check
export IROH_INTEROP="$PWD/pkg/iroh/interop/target/release/iroh-interop"
step blood test
step blood lint
echo; echo "all of it passed"
