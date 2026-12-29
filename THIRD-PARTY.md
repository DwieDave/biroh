# What comes from others

Everything else in this repository is under the MIT license in [`LICENSE`](LICENSE).

## In the source

| What | From | License | Text |
|---|---|---|---|
| `pkg/iroh`, `pkg/iroh/live`: how iroh's keys, relay frames, relay login and relay behave, some of its numbers and texts, and test cases | [iroh](https://github.com/n0-computer/iroh) 1.7.0, Copyright 2025 N0, INC. | MIT or Apache-2.0, used under MIT | [`pkg/iroh/LICENSE.iroh`](pkg/iroh/LICENSE.iroh), which names the files |
| the same, for `live/link.blood`, `live/server.blood` and `live/crew.blood`: iroh's relay has parts derived from Tailscale's | [Tailscale](https://github.com/tailscale/tailscale), Copyright (c) 2020 Tailscale Inc & AUTHORS | BSD-3-Clause | [`pkg/iroh/LICENSE.tailscale`](pkg/iroh/LICENSE.tailscale) |
| `pkg/iroh/roots.blood`: the certificates of the authorities that Mozilla trusts | [webpki-root-certs](https://github.com/rustls/webpki-roots) 1.0.12, from the [Common CA Database](https://www.ccadb.org/) | CDLA-Permissive-2.0 | [`pkg/iroh/LICENSE.roots`](pkg/iroh/LICENSE.roots) |

## Fetched when you build, not in the repository

- [bquic](https://github.com/DwieDave/bquic) (MIT), pinned in [`package.lock`](package.lock), with OpenSSL (Apache-2.0) as built libraries. **Whoever ships a program with biroh ships both** and has to carry what [bquic's list](https://github.com/DwieDave/bquic/blob/v0.3.5/THIRD-PARTY.md) names.
- Blood's packages `http`, `html`, `schedule`, `tls`, `tls.io` and `uint` (MIT), pinned in [`package.lock`](package.lock).
- The crates of the test program `pkg/iroh/interop`, iroh among them, pinned in its `Cargo.lock`. They end up in that program only, and it is not part of the repository.

## Names

OpenSSL is a trademark of the OpenSSL Software Foundation. iroh is the name of number zero's project. Neither they nor any other project named here has anything to do with this repository or endorses it.
