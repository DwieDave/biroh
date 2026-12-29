#!/bin/sh
# Builds this example for an iPhone and for its simulator, and links it with the OpenSSL that bquic brings. It runs nothing.
# Needs Blood and Xcode with the SDK of iOS.
set -eu
cd "$(dirname "$0")/../.."
work=${TMPDIR:-/tmp}/biroh-on-ios
rm -rf "$work"
mkdir -p "$work"
export BLOOD_IOS_SDK=$(xcrun --sdk iphoneos --show-sdk-path)
export BLOOD_IOS_SIMULATOR_SDK=$(xcrun --sdk iphonesimulator --show-sdk-path)
native=$(blood pkg info bquic.native | sed -n 's/^ *cached: //p')
[ -d "$native/ios/lib" ] || { echo "bquic's libraries for iOS are not there: run blood pkg fetch" >&2; exit 1; }

# Blood's archive has biroh, bquic and its C, but not OpenSSL: whoever links the app names the two libraries.
build() { # Blood's target, clang's, SDK, folder of the libraries
    blood build ios --emit staticlib --emit-header "$work/ios.h" --target "$1" -o "$work/$1.a"
    clang -std=c11 -Wall -Wextra -O2 -target "$2" -isysroot "$3" -I "$work" examples/ios/main.c "$work/$1.a" "$4/libssl.a" "$4/libcrypto.a" -o "$work/$1"
    echo "ok: $1 is built and linked"
}
build ios-arm64 arm64-apple-ios17.4 "$BLOOD_IOS_SDK" "$native/ios/lib"
build ios-sim-arm64 arm64-apple-ios17.4-simulator "$BLOOD_IOS_SIMULATOR_SDK" "$native/ios-sim/lib"
