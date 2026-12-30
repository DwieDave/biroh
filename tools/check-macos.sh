#!/bin/sh
# CI's steps for macOS, on your own Mac with Apple silicon, for when GitHub has none free. Takes some minutes, needs Blood 0.0.23,
# Rust and Xcode with the SDK of iOS, and changes nothing that is committed.
#     tools/check-macos.sh
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -sm)" = "Darwin arm64" ] || { echo "only for macOS on Apple silicon" >&2; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "there are changes that are not committed" >&2; exit 1; }
step() { echo; echo "== $*"; "$@"; }

echo "commit $(git rev-parse HEAD), macOS $(sw_vers -productVersion), SDK $(xcrun --show-sdk-version)"
clang -v 2>&1 | head -1
blood --version

step cargo build --release --locked --manifest-path pkg/iroh/interop/Cargo.toml
step blood pkg fetch
step blood check
step examples/ios/build.sh
export IROH_INTEROP=/none
step blood test --skip-tag iroh
export IROH_INTEROP="$PWD/pkg/iroh/interop/target/release/iroh-interop"
step blood test
step blood lint
echo; echo "all of it passed"
