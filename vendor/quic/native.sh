#!/bin/sh
# Builds the C libraries `quic` links, static, from pinned sources into ./native/macos or ./native/linux.
# Those for macOS on Apple silicon and for Linux on x86-64 are in the repository. On Linux arm64 run it once after cloning:
# it takes the place of the other one. It does nothing when the folder is already what this file describes.
# OpenSSL is built with openssl.patch and ngtcp2 with ngtcp2.patch, see README.md.
# Needs a C compiler, make, patch, perl, curl and xz-capable tar: on macOS that is Xcode's command line tools.
set -eu
cd "$(dirname "$0")"
here=$PWD

OPENSSL=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
# Before 3.3.1 SSL_free_buffers, which quic_shim.c calls, could free what was still in use (CVE-2024-4741).
[ "$(printf '%s\n' 3.3.1 "$OPENSSL" | sort -V | head -1)" = 3.3.1 ] || { echo "OpenSSL $OPENSSL is older than 3.3.1" >&2; exit 1; }
NGTCP2=1.27.0
NGTCP2_SHA256=47a45831928b84f6829834326820b25ecc5728a4971dd1b0cbd7dd4aed99c4d7

case $(uname -s) in Darwin) os=macos ;; Linux) os=linux ;; *) echo "only for macOS and Linux" >&2; exit 1 ;; esac
want="$(uname -m) $(cat native.sh openssl.patch ngtcp2.patch | cksum)"
[ "$(cat "native/$os/built" 2>/dev/null)" = "$want" ] && exit 0

work=$(mktemp -d "${TMPDIR:-/tmp}/quic-native.XXXXXX")
trap 'rm -rf "$work"' EXIT
jobs=$(getconf _NPROCESSORS_ONLN)
# The oldest macOS Blood builds for.
export MACOSX_DEPLOYMENT_TARGET=15.0
# No date of the build in the libraries: 2026-12-01, OpenSSL $OPENSSL's own.
export SOURCE_DATE_EPOCH=1796083200 ZERO_AR_DATE=1

fetch() { # url, sha256, file
    echo "fetching $1"
    curl -fsSL "$1" -o "$work/$3"
    if command -v sha256sum >/dev/null; then sum=$(sha256sum "$work/$3"); else sum=$(shasum -a 256 "$work/$3"); fi
    [ "${sum%% *}" = "$2" ] || { echo "$1: sha256 is ${sum%% *}, not $2" >&2; exit 1; }
    tar -xf "$work/$3" -C "$work"
}
quietly() { "$@" > "$work/log" 2>&1 || { tail -40 "$work/log" >&2; exit 1; }; }

fetch "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL/openssl-$OPENSSL.tar.gz" "$OPENSSL_SHA256" openssl.tar.gz
fetch "https://github.com/ngtcp2/ngtcp2/releases/download/v$NGTCP2/ngtcp2-$NGTCP2.tar.xz" "$NGTCP2_SHA256" ngtcp2.tar.xz
# Every line around a change has to be as expected.
quietly patch -p1 -F0 -d "$work/openssl-$OPENSSL" -i "$here/openssl.patch"
quietly patch -p1 -F0 -d "$work/ngtcp2-$NGTCP2" -i "$here/ngtcp2.patch"

echo "building OpenSSL $OPENSSL"
cd "$work/openssl-$OPENSSL"
# Only what TLS 1.3 for QUIC needs. No config file is read: on macOS /etc/ssl's belongs to another library.
# The prefix ends up in the library as where to look for modules, so it is one that does not exist.
quietly ./Configure --prefix=/nonexistent --libdir=lib --openssldir=/etc/ssl no-shared no-tests no-apps no-docs \
    no-module no-legacy no-engine no-dso no-autoload-config no-comp no-ssl3 no-tls1 no-tls1_1 no-dtls no-quic \
    no-cms no-ct no-ocsp no-srp no-psk no-ts no-gost no-idea no-seed no-camellia no-aria no-bf no-cast no-des \
    no-md4 no-mdc2 no-rc2 no-rc4 no-rmd160 no-whirlpool no-sm2 no-sm3 no-sm4 no-siphash no-slh-dsa no-ml-dsa \
    no-tls1_2 no-dsa no-dh no-ec2m no-ocb no-siv no-cmac no-blake2 no-argon2 no-scrypt no-cmp no-http no-rfc3779 \
    no-srtp no-multiblock no-ui-console
quietly make -j"$jobs" build_libs
quietly make install_dev DESTDIR="$work/dest"
mv "$work/dest/nonexistent" "$work/out"

echo "building ngtcp2 $NGTCP2"
cd "$work/ngtcp2-$NGTCP2"
# configure asks for pkg-config even when, as here, everything it would look up is given: `true` stands in.
quietly env PKG_CONFIG=/usr/bin/true OPENSSL_CFLAGS="-I$work/out/include" OPENSSL_LIBS="-L$work/out/lib -lssl -lcrypto" CFLAGS="-O2" \
    ./configure --prefix="$work/out" --libdir="$work/out/lib" --enable-lib-only --disable-shared --enable-static --with-openssl
quietly make -j"$jobs"
quietly make install

cd "$here"
rm -rf "native/$os"
mkdir -p "native/$os/lib"
cp -R "$work/out/include" "native/$os/include"
cp "$work/out/lib/libssl.a" "$work/out/lib/libcrypto.a" "$work/out/lib/libngtcp2.a" "$work/out/lib/libngtcp2_crypto_ossl.a" "native/$os/lib/"
echo "$want" > "native/$os/built"
