# What comes from others

Everything else in this repository is under the MIT license in [`LICENSE`](LICENSE).

## In the source

| What | From | License | Text |
|---|---|---|---|
| `pkg/iroh`, `pkg/iroh/live`: how iroh's keys, relay frames, relay login and relay behave, and test cases | [iroh](https://github.com/n0-computer/iroh) 1.7.0, Copyright 2025 N0, INC. | MIT or Apache-2.0, used under MIT | [`pkg/iroh/LICENSE.iroh`](pkg/iroh/LICENSE.iroh), which names the files |
| the same, for `live/link.blood` and `live/server.blood`: iroh's relay has parts derived from Tailscale's | [Tailscale](https://github.com/tailscale/tailscale), Copyright (c) 2020 Tailscale Inc & AUTHORS | BSD-3-Clause | [`pkg/iroh/LICENSE.tailscale`](pkg/iroh/LICENSE.tailscale) |
| `pkg/iroh/roots.blood`: the certificates of the authorities that Mozilla trusts | [webpki-root-certs](https://github.com/rustls/webpki-roots) 1.0.12, from the [Common CA Database](https://www.ccadb.org/) | CDLA-Permissive-2.0 | [`pkg/iroh/LICENSE.roots`](pkg/iroh/LICENSE.roots) |
| `vendor/quic`: Blood's package `quic`, with changes of ours | [Blood](https://github.com/anomalyco/blood) 0.0.23, `pkg/quic`, Copyright (c) 2026 Anomaly | MIT | [`vendor/quic/LICENSE`](vendor/quic/LICENSE) |

## In the built libraries, `vendor/quic/native`

Static libraries and their headers, built by [`vendor/quic/native.sh`](vendor/quic/native.sh) from the released sources, which it checks against the SHA-256 written in it. OpenSSL's is changed in one line by [`vendor/quic/openssl.patch`](vendor/quic/openssl.patch), which is OpenSSL's own later commit `9b810d9256`, and ngtcp2's in three places by [`vendor/quic/ngtcp2.patch`](vendor/quic/ngtcp2.patch). [`vendor/quic/README.md`](vendor/quic/README.md#the-c-libraries) explains both.

| What | Version | License | Text |
|---|---|---|---|
| `libssl.a`, `libcrypto.a`, `include/openssl`: [OpenSSL](https://www.openssl.org), Copyright The OpenSSL Project Authors | 3.5.10, patched | Apache-2.0 | [`vendor/quic/LICENSE.openssl`](vendor/quic/LICENSE.openssl) |
| `libngtcp2.a`, `libngtcp2_crypto_ossl.a`, `include/ngtcp2`: [ngtcp2](https://github.com/ngtcp2/ngtcp2), Copyright (c) 2016 to 2026 ngtcp2 contributors | 1.27.0, patched | MIT | [`vendor/quic/LICENSE.ngtcp2`](vendor/quic/LICENSE.ngtcp2) |
| inside `libngtcp2.a`: files from [nghttp2](https://github.com/nghttp2/nghttp2) | as in ngtcp2 1.27.0 | MIT | [`vendor/quic/LICENSE.nghttp2`](vendor/quic/LICENSE.nghttp2) |
| inside `libngtcp2.a`: random numbers from [PCG](https://github.com/imneme/pcg-c) | as in ngtcp2 1.27.0 | Apache-2.0 or MIT, used under MIT | [`vendor/quic/LICENSE.pcg`](vendor/quic/LICENSE.pcg) |

## Fetched when you build, not in the repository

- Blood's packages `http`, `html`, `schedule`, `tls`, `tls.io` and `uint` (MIT), pinned in [`package.lock`](package.lock).
- The crates of the test program `pkg/iroh/interop`, iroh among them, pinned in its `Cargo.lock`. They end up in that program only, and it is not part of the repository.

## Names

OpenSSL is a trademark of the OpenSSL Software Foundation. iroh is the name of number zero's project. Neither they nor any other project named here has anything to do with this repository or endorses it.
