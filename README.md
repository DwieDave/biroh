# biroh [![ci](https://github.com/DwieDave/biroh/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/DwieDave/biroh/actions/workflows/ci.yml)

biroh connects two programs by their public keys, directly or through a relay server. It is written in [Blood](https://github.com/anomalyco/blood) and speaks the protocol of [iroh](https://github.com/n0-computer/iroh) 1.7.0, so either program can also be an iroh one.

**Pre-alpha: don't protect anything with it.** Nobody has audited this code or the cryptography and TLS it takes from Blood. The rest of the cryptography is OpenSSL's.
iroh's authors have no part in this project. It was formerly called blood-iroh.

## Add it
You need Blood 0.0.28. Put this into `package.blood`, then run `blood pkg lock`:
```blood
deps: [
    Dep { name: "iroh", source: .Git { url: "https://github.com/DwieDave/biroh.git", tag: "v0.4.12", path: "pkg/iroh" }, caps: [.Clock, .Net, .Random] }
    Dep { name: "iroh.live", source: .Git { url: "https://github.com/DwieDave/biroh.git", tag: "v0.4.12", path: "pkg/iroh/live" }, caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler], allow_ffi: true }
    Dep { name: "bquic.native", source: .Git { url: "https://github.com/DwieDave/bquic.git", tag: "v0.3.14", path: "pkg/bquic/native" }, caps: [], allow_ffi: true }
]
grants: [
    Grant { source: .Git { url: "https://github.com/DwieDave/biroh.git", path: "pkg/iroh/portmap" }, via: ["iroh.live", "iroh.portmap"], caps: [.Clock, .Net, .Random] }
    Grant { source: .Blood, via: ["iroh.live", "http"], caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler] }
    Grant { source: .Blood, via: ["iroh.live", "http", "schedule"], caps: [.Clock] }
    Grant { source: .Blood, via: ["iroh.live", "http", "tls.io"], caps: [.Fs, .Net] }
    Grant { source: .Blood, via: ["iroh.live", "http", "tls"], caps: [.Fs] }
    Grant { source: .Git { url: "https://github.com/DwieDave/bquic.git", path: "pkg/bquic" }, via: ["iroh.live", "bquic"], allow_ffi: true }
    Grant { source: .Git { url: "https://github.com/DwieDave/bquic.git", path: "pkg/bquic/live" }, via: ["iroh.live", "bquic.live"], caps: [.Clock, .Net], allow_ffi: true }
    Grant { source: .Git { url: "https://github.com/DwieDave/bquic.git", path: "pkg/bquic/wire" }, via: ["iroh.live", "bquic.wire"], allow_ffi: true }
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
| Notice by itself that the machine changed networks | yes, within about half a second |
| Port mapping at the router | yes, with `port_mapping`. Tried with our own test routers only |
| Offer our own IPv6 address by itself | yes, one of them |
| [Decide who may connect](docs/connections.md#who-may-come-in) before the handshake | yes, with `ask_first` |
| Send before the handshake is over (0-RTT), record connections for qlog | yes, both are off unless you turn them on |
| Plug in a lookup of your own | yes, with `own_lookup` |
| Add and remove relays while bound | yes, with `add_relay` and `remove_relay` |
| Search in the local network | no |

## Speed
| During a large transfer | biroh | with `.Bbr` | iroh 1.7.0 |
|---|--:|--:|--:|
| Short message and its echo, no line between | 0.31 ms | 0.29 ms | 3.4 ms |
| The same on a 20 Mbit/s line with a long queue | 456 ms | 128 ms | 477 ms |
| The same with a short queue | 114 ms | 90 ms | 114 ms |
| The same on a 100 ms line | 112 ms | 111 ms | 118 ms |
| The transfer itself, 100 ms line | 8.8 MB/s | 8.8 MB/s | 8.6 MB/s |
| Most memory the sender used, 100 ms line | 10.6 MB | 10.6 MB | 15.3 MB |

Medians of 16 to 20 runs on one Mac with simulated lines, 27 December 2026. The first and the last row were measured on a calm Mac, the others on a busy one, with transfers of 40 seconds. "biroh" is the default, CUBIC. With the short queue it is level with iroh. A message alone takes longer through our https relay than through iroh's, 0.19 ms against 0.17. [All results](docs/benchmarks.md) say how, and where else biroh is slower.

iroh's default is CUBIC too. **If you come from 0.2.2, messages wait longer during a large transfer:** 456 ms instead of 129 in the median, on the line with the long queue. `congestion: .Bbr` in `iroh.Config` makes them quick again. [This is what it trades](docs/connections.md#speed-settings).

## Platforms
macOS 15 or later on Apple silicon, and Linux on x86-64 and arm64. There is nothing to build first, since [bquic](https://github.com/DwieDave/bquic), our QUIC, brings OpenSSL built for all three. Windows isn't supported.

## More
- [Connections](docs/connections.md): addresses, settings and limits
- [Relays](docs/relays.md): your own, the public ones, proxies
- [bquic](https://github.com/DwieDave/bquic): QUIC and TLS under it, and how its OpenSSL is built
- [Tests and CI](docs/testing.md)
- [Changes](docs/changes.md)

MIT [license](LICENSE). Parts from others keep their own, see [THIRD-PARTY.md](THIRD-PARTY.md).
