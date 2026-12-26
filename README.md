# biroh [![ci](https://github.com/DwieDave/biroh/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/DwieDave/biroh/actions/workflows/ci.yml)

biroh connects two programs by their public keys, directly or through a relay server. It is written in [Blood](https://github.com/anomalyco/blood) and speaks the protocol of [iroh](https://github.com/n0-computer/iroh) 1.7.0, so either program can also be an iroh one.

**Pre-alpha: don't protect anything with it.** Nobody has audited this code or the cryptography and TLS it takes from Blood. The rest of the cryptography is OpenSSL's.
iroh's authors have no part in this project. It was formerly called blood-iroh.

## Add it
You need Blood 0.0.23. Put this into `package.blood`, then run `blood pkg lock`:
```blood
deps: [
    Dep { name: "iroh", source: .Git { url: "https://github.com/DwieDave/biroh.git", tag: "v0.3.0", path: "pkg/iroh" }, caps: [.Clock, .Net, .Random] }
    Dep { name: "iroh.live", source: .Git { url: "https://github.com/DwieDave/biroh.git", tag: "v0.3.0", path: "pkg/iroh/live" }, caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler], allow_ffi: true }
    Dep { name: "bquic.native", source: .Git { url: "https://github.com/DwieDave/bquic.git", tag: "v0.1.0", path: "pkg/bquic/native" }, caps: [], allow_ffi: true }
]
grants: [
    Grant { via: ["iroh.live", "http"], caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler] }
    Grant { via: ["iroh.live", "http", "schedule"], caps: [.Clock] }
    Grant { via: ["iroh.live", "http", "tls.io"], caps: [.Fs, .Net] }
    Grant { via: ["iroh.live", "http", "tls"], caps: [.Fs] }
    Grant { via: ["iroh.live", "bquic"], allow_ffi: true }
    Grant { via: ["iroh.live", "bquic.live"], caps: [.Clock, .Net], allow_ffi: true }
    Grant { via: ["iroh.live", "bquic.wire"], allow_ffi: true }
]
```

## Example
This prints `hello`:
```blood
/// Two endpoints in one program: one says hello, the other echoes it.
namespace two

pub fn main() -> u8 fails { iroh.Error, std.os.Errno, std.Malformed } {
    provide { std.sys.Host, bquic.native.Native, iroh.live.Live } {
        let config = iroh.Config { alpns: ["echo/1"], listen: [std.sys.SocketAddr.localhost(0)] }
        let (near_key, far_key) = (iroh.SecretKey.generate()?, iroh.SecretKey.generate()?)
        defer near_key.wipe()
        defer far_key.wipe()
        let near = iroh.Endpoint.bind(near_key, config)?
        let far = iroh.Endpoint.bind(far_key, config)?
        let conn = iroh.Endpoint.connect(near, iroh.Endpoint.address(far)?, "echo/1")?
        let heard = std.bytes.Bytes.new()
        loop {
            if iroh.Endpoint.next(far, 10)? is .Some(.Readable { stream }) {
                let part = std.bytes.Bytes.new()
                let end = iroh.Endpoint.read(stream, mut part, 1_024)?.fin
                let _ = iroh.Endpoint.write(stream, part.view_of())?
                if end { iroh.Endpoint.finish(stream)? }
            }
            match iroh.Endpoint.next(near, 10)? {
                .Some(.Connected { .. }) => {
                    let stream = iroh.Endpoint.open(conn)?
                    let _ = iroh.Endpoint.write(stream, "hello")?
                    iroh.Endpoint.finish(stream)?
                },
                .Some(.Readable { stream }) => if iroh.Endpoint.read(stream, mut heard, 1_024)?.fin {
                    std.sys.Stdio.eprintln(heard.to_str()?)
                    return 0
                },
                .Some(.Closed { .. }) => return 1,
                _ => {},
            }
        }
    }
}
```

## What works
| | |
|---|---|
| Connect to iroh, and let iroh connect | yes |
| Directly over UDP, or through a relay | yes |
| Move from the relay to a direct address that nobody named | yes, also with iroh |
| Find a program by its key | yes, through a lookup server you name |
| Run your own relay | yes |
| Direct paths through real home routers | not tried yet |
| Datagrams, one-way streams | yes |
| Notice by itself that the machine changed networks | no, you call `network_changed` |
| Port mapping at the router, offering our own IPv6 addresses by itself | not yet |
| 0-RTT, deciding about a caller before the handshake, qlog | not yet |
| Plugging in a lookup of your own, adding relays while bound | not yet; `add_address` and `set_relay` do a part of it |
| Search in the local network | no |

## Speed
| | biroh 0.2, BBR | iroh 1.7.0 |
|---|--:|--:|
| Short message and its echo, no line between | 0.09 ms | 0.14 ms |
| The same during a large transfer, 20 Mbit/s line with a long queue | 47 ms | 470 ms |
| The same with a short queue | 47 ms | 120 ms |
| The slowest echo in 40 s of transfer, 100 ms line | 140 ms | 113 ms |
| Large transfer, 12 s, 100 ms line | 11.18 MB/s | 11.26 MB/s |
| Most memory the sender used in it | 8.1 MB | 15.2 MB |

Medians of six runs on one Mac with simulated lines, 25 and 26 December 2026. Commit `09278f8`, shortly before v0.2.0; the 40 s row has v0.2.2's ngtcp2. The lead on the 20 Mbit/s line comes from BBR, 0.2's default: with CUBIC biroh's echo takes about as long as iroh's. [All results](docs/benchmarks.md) say how, and where biroh is slower.

Since 0.3 the default is CUBIC, as in iroh. **If you come from 0.2.2, messages wait longer during a large transfer:** 456 ms instead of 107 in the median, on the 20 Mbit/s line with a long queue. `congestion: .Bbr` in `iroh.Config` makes short messages quicker during a large transfer. In exchange the transfer is slower on a busy machine, and it takes more than its share of a line with a short queue.

## Platforms
macOS 15 or later on Apple silicon and Linux on x86-64: nothing to build first, OpenSSL comes built with [bquic](https://github.com/DwieDave/bquic), our QUIC.
**Linux on arm64: a program that depends on biroh doesn't link yet,** because bquic brings no OpenSSL for it. Until it does, [build both in a clone](docs/linux-arm64.md). Windows isn't supported.

## More
- [Connections](docs/connections.md): addresses, settings and limits
- [Relays](docs/relays.md): your own, the public ones, proxies
- [bquic](https://github.com/DwieDave/bquic): QUIC and TLS under it, and how its OpenSSL is built
- [Tests and CI](docs/testing.md)
- [Changes](docs/changes.md)

MIT [license](LICENSE). Parts from others keep their own, see [THIRD-PARTY.md](THIRD-PARTY.md).
