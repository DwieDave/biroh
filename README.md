# blood-iroh

[iroh](https://github.com/n0-computer/iroh) 1.7's wire protocol in [Blood](https://github.com/anomalyco/blood): connections between two programs that know each other by a public key, directly over UDP or through a relay.

**Pre-alpha and unaudited. Don't use it to protect anything.** Nobody has reviewed this code. The cryptography comes from OpenSSL and from Blood's `std.crypto` and `tls`, and Blood itself calls the last two unaudited.

**macOS on Apple silicon only, so far.** The C libraries for Linux are not in the repository yet.

This is not iroh and not from its authors: number zero (N0, INC.) has nothing to do with it. "iroh" names the protocol it speaks.

## Packages

| Package | Folder | What it is |
|---|---|---|
| `iroh` | `pkg/iroh` | keys and ids, the `iroh.Endpoint` service, the relay's frames. No C, and `iroh.Endpoint.Test` connects endpoints in memory for your tests |
| `iroh.live` | `pkg/iroh/live` | `iroh.live.Live`, the service over UDP and relays; `RelayServer`; `DiscoveryServer`; `Reflector` |
| `quic` | `vendor/quic` | Blood's own `quic` with a patch, ngtcp2 and OpenSSL. Takes the place of Blood's: a program can hold only one of the two |
| `iroh_speed` | `pkg/iroh/speed` | the tool behind the tables below. Its relay lets in whoever brings the fixed token `speed`: it is for measuring on 127.0.0.1, nothing else |

## Adding it

Needs Blood 0.0.23. On a Mac with Apple silicon nothing has to be built first, the C libraries are in the repository. For Linux they are not: see [`vendor/quic/README.md`](vendor/quic/README.md#the-c-libraries).

In `package.blood`:

```blood
deps: [
    Dep { name: "iroh", source: .Git { url: "https://github.com/DwieDave/blood-iroh.git", tag: "v0.1.0", path: "pkg/iroh" }, caps: [.Clock, .Net, .Random] }
    Dep { name: "iroh.live", source: .Git { url: "https://github.com/DwieDave/blood-iroh.git", tag: "v0.1.0", path: "pkg/iroh/live" }, caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler], allow_ffi: true }
    Dep { name: "quic", source: .Git { url: "https://github.com/DwieDave/blood-iroh.git", tag: "v0.1.0", path: "vendor/quic" }, caps: [.Clock, .Fs, .Net], allow_ffi: true }
]
grants: [
    Grant { via: ["iroh.live", "http"], caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler] }
    Grant { via: ["iroh.live", "http", "schedule"], caps: [.Clock] }
    Grant { via: ["iroh.live", "http", "tls.io"], caps: [.Fs, .Net] }
    Grant { via: ["quic", "tls"], caps: [.Fs] }
]
```

Then `blood pkg lock`, and this prints `you asked: who is there?`:

```blood
/// Two endpoints on this machine: one asks, the other answers.
namespace two

priv const ALPN: str = "hello/1"

priv fn bound() -> iroh.Binding needs { iroh.Endpoint, std.sys.Random } fails { iroh.Error, std.os.Errno } {
    let key = iroh.SecretKey.generate()?
    defer key.wipe()
    iroh.Endpoint.bind(key, iroh.Config { alpns: [ALPN.clone()], listen: [std.sys.SocketAddr.localhost(0)] })?
}

pub fn main() -> u8 fails { iroh.Error, std.os.Errno, std.Malformed } {
    provide { std.sys.Host, quic.Native, iroh.live.Live } {
        let (near, far) = (bound()?, bound()?)
        defer iroh.Endpoint.close(near) ?? ()
        defer iroh.Endpoint.close(far) ?? ()
        let conn = iroh.Endpoint.connect(near, iroh.Endpoint.address(far)?, ALPN)?
        // Each endpoint does its work in `next`. Two programs would each have a loop of their own.
        loop {
            match iroh.Endpoint.next(near, 10)? {
                .Some(.Connected { .. }) => {
                    let ask = iroh.Endpoint.open(conn)?
                    let _ = iroh.Endpoint.write(ask, "who is there?")?
                    iroh.Endpoint.finish(ask)?
                },
                .Some(.Readable { stream }) => {
                    let heard = std.bytes.Bytes.new()
                    if iroh.Endpoint.read(stream, mut heard, 1_024)?.fin {
                        std.sys.Stdio.eprintln(heard.to_str()?)
                        return 0
                    }
                },
                .Some(.Closed { .. }) => return 1,
                _ => {},
            }
            if iroh.Endpoint.next(far, 10)? is .Some(.Readable { stream }) {
                let asked = std.bytes.Bytes.new()
                if iroh.Endpoint.read(stream, mut asked, 1_024)?.fin {
                    let _ = iroh.Endpoint.write(stream, "you asked: ${asked.to_str()?}")?
                    iroh.Endpoint.finish(stream)?
                }
            }
        }
    }
}
```

## What works

- **Identity.** Keys are generated, parsed, stored and signed with; ids are read and written in the forms iroh prints (hex, base32, z-base-32).
- **Connections with iroh 1.7.0, both ways,** directly and through its relay or ours, over http and https. Two-way streams; no datagrams, no one-way streams.
- **Every address at once.** `Endpoint.connect` tries the relay and up to 16 direct addresses side by side, and the first that gets through to the right id is the connection. The peer's app hears of one connection only. If the relay was first and one of the direct addresses works too, the connection moves there, also with a peer that is iroh.
- **The nearest of several relays.** With `iroh.Config.relays` an endpoint asks each one for `/ping` and takes whichever answers fastest: at the start, every five minutes, after `Endpoint.network_changed` and when its relay goes away. It changes only for one that takes at most two thirds of the time, as iroh does, and connections stay where they are.
- **The peer's relay may be another than ours.** An endpoint that has a relay also connects to the one its peer is on, for as long as a connection needs it and a minute more. That relay is dialled without our token and checked as ours is, but for a pinned CA. It stays out of reach if our own goes through a proxy, or if it has no TLS and ours has.
- **Finding a peer by its id.** With `iroh.Config.lookup` an endpoint says where it is at a server that speaks [pkarr](https://pkarr.org), such as [iroh-dns-server](https://github.com/n0-computer/iroh/tree/main/iroh-dns-server), in a record signed with its key, and `Endpoint.connect` needs only an id: it asks that server, and at the same time a name server if `dns` names a domain. What they say is where to knock, never who is there. iroh endpoints with the same server are found, and find ours. Told are the relay and, with `direct`, the IP addresses: at every change and every five minutes.
- **From the relay to a direct path and back.** A connection made through the relay looks for a direct path and moves there, and back within about 6 seconds when that path dies. Streams carry on, `Event.Moved` tells. This part is a protocol of our own (`punch.blood`; its messages begin with `ff-offer` and `ff-probe`, and changing those bytes cuts off older versions), so finding an address nobody named works between two of our endpoints only. With iroh a connection stays where it began.
  - An endpoint that was dialled gives its addresses away only after `Endpoint.trust`.
  - `Endpoint.network_changed` says that the machine's network is another now. Without it, only the probes notice a dead path.
  - For two endpoints behind different NATs to meet, somebody outside has to tell each its public address. The relay's host does: iroh's by QUIC address discovery, at the port in `iroh.Relay.discovery_port` (7842 unless it was changed), ours with a `DiscoveryServer`, which iroh asks too, or with a `Reflector`, a small STUN server for our endpoints only, named in `reflectors` or `reflector_port`.
- **Relays with TLS.** An `https://` relay is checked against the system's roots, against those in `iroh.Config.roots` instead (`iroh.MOZILLA_ROOTS` is the list iroh has built in), or against the one CA whose SHA-256 is in `iroh.Relay.ca_sha256`. The same goes for a lookup server. There is no way to skip that. An `http://` relay gets a token only when it is on this machine and no proxy is in between.
- **Packets as long as the path carries,** up to 8,940 bytes. Probing finds the length, so there is nothing to set. `iroh.Config.max_packet` lowers that maximum, for both directions, since the peer is told.
- **A loop of your own.** `Endpoint.next` waits and works. An app that waits for other sockets as well takes the poller with `Endpoint.lend` and calls `Endpoint.work`. That one never looks up names, since a resolver can take many seconds: it hands out `Event.LookUp`, and until `Endpoint.found` gets the answer the relay stays down.

## What does not

- **No server unless you name one.** A plain `iroh.Config` has no relay and looks nothing up; `iroh.Config.n0` names number zero's, see below. There is no search in the local network and none in the BitTorrent DHT.
- **Our own IPv6 addresses** are offered only if `listen` names them one by one, or once the relay's host has told the one that `[::]` has to the outside.
- **Between iroh and us the address goes unused.** Each learns its own, but they do not exchange them: iroh 1.7 does that inside its multipath extension, which ngtcp2 does not have.
- **A `DiscoveryServer` can be filled up.** It has 4,096 places and does not check where a first packet came from, so whoever sends enough of them from made-up addresses takes all places for 10 seconds, again and again. Until that ends no new endpoint learns its public address. The relay goes on.
- **It stays on the relay** between two symmetric NATs, between a symmetric and a port-restricted one, and where UDP is blocked. Everything else about NATs has been tried on loopback only, never across a real one.
- **The system's roots on a Mac** are OpenSSL's (`/etc/ssl`, or the file `SSL_CERT_FILE` names), not the Keychain's.
- **Linux** compiles from the same sources but has not been tried with this repository. Windows is not supported.
- **One stream** carries at most 1.25 MB that its reader has not taken, about 100 Mbit/s at a round trip of 100 ms.
- **BBR instead of CUBIC.** Congestion control is ngtcp2's BBR, which keeps keys quick beside a stream. When the shortest round trip grows without the address changing, as when a VPN comes up, it is slow for about 10 seconds. Beside a CUBIC connection it gives way where the line has a deep queue.
- **A proxy that refuses and hangs up** before the empty line that ends its answer is reported as having hung up; its status is lost.
- **`iroh.Endpoint.Test` takes more than the real one:** any `max_packet`, a token in the clear and a proxy's `hello` without its empty line. `iroh.live.Live` refuses those with `Error.Invalid`.

## Number zero's servers

`iroh.Config.n0(alpns)` is what iroh's own preset sets: the nearest of four public relays, which are also asked for our public address, a lookup server at `dns.iroh.link`, Mozilla's roots. With it an id is all that `connect` needs:

```blood
let near = iroh.Endpoint.bind(key, iroh.Config.n0([ALPN.clone()]))?
let conn = iroh.Endpoint.connect(near, iroh.EndpointAddr { id }, ALPN)?
```

**Those servers are not ours.** They belong to number zero (N0, INC.), who neither know nor endorse this repository. Their [public relays](https://docs.iroh.computer/iroh-services/relays/public) are for development and hobby use only, with rate limits, for the latest iroh only and without any guarantee that they are up or stay. They see your IP address, your id and whom you talk to or look up, never what you say. Anyone who knows your id can look up which relay you are on.

Meeting by id through them works. A public address from them we have not seen yet: from the one network we tried, in December 2026, the relay in Europe answered neither iroh 1.7.0 nor us at UDP port 7842. Without that address two endpoints behind different NATs stay on the relay.

For anything that others rely on, run your own: a `RelayServer` with a `DiscoveryServer` from here or iroh's `iroh-relay`, and iroh's `iroh-dns-server`. Name them the same way:

```blood
iroh.Config {
    alpns: [ALPN.clone()]
    relays: [iroh.Relay { url: "https://relay-1.example", discovery_port: .Some(7842) }, iroh.Relay { url: "https://relay-2.example", discovery_port: .Some(7842) }]
    lookup: .Some(iroh.Lookup { url: "https://dns.example/pkarr", dns: .Some("dns.example") })
    listen: [std.sys.SocketAddr.unspecified(0)]
}
```

The tests talk to 127.0.0.1 only. One more goes to number zero's servers, with keys made for it, and runs only with `IROH_N0=1`.

### Proxies

The packages read no proxy variables: `HTTPS_PROXY` and its like do nothing here, and without a word from you a relay is dialled directly. If a relay has to be reached through an HTTP proxy, say so in `iroh.Relay.proxy`: the proxy's host and port, whether it is spoken to over TLS, and in `hello` the whole CONNECT request it gets first, with a login if it wants one. The package sends that, waits for a 2xx and goes on inside the tunnel; anything else, also a proxy that cannot be reached or says nothing, comes back as `Event.RelayFailed`, with the reason as text and as data. Direct paths are UDP and go past the proxy.

```blood
iroh.Relay {
    url: "https://relay.example"
    proxy: .Some(iroh.Proxy { host: "proxy.example", port: 3128, hello: "CONNECT relay.example:443 HTTP/1.1\r\nHost: relay.example:443\r\n\r\n" })
}
```

## A relay

`iroh.live.RelayServer` passes packets between endpoints that proved their ids, iroh's and ours. It sees who talks to whom and how much, never what. `RelayServer.bind` starts it and `step` does its work.

- **You decide who gets in,** with a layer for `iroh.live.Admission`. `Admission.Listed(ids, token)` lets in those ids and whoever brings the token, and nobody else.
- **Without a certificate** it speaks http and listens on this machine only.
- **Limits:** 10 seconds to log in, 16 kB of request head, 64 kB a packet, 1,024 clients, 4 connections per id (one more ends the oldest), 256 kB waiting per client. What comes on top of that is dropped, and QUIC sends it again. Those who have not logged in have 256 places of their own, 32 per host.
- **It speaks version 3 of the relay protocol only,** which iroh has from 1.6 on. One thread decides everything; under load up to three more read, decrypt, encrypt and write. A renewed certificate needs a restart.

Beside it, in a task of its own and with the same certificate, `iroh.live.DiscoveryServer` tells endpoints their public address over UDP. Without it two endpoints behind different NATs stay on the relay.

## Changes since 0.1

New, and nothing to do for whoever does not use it: `Config.relays`, `Config.lookup`, `Config.roots` with `MOZILLA_ROOTS`, `Config.n0`, `Relay.discovery_port`, `DiscoveryServer`; dialling every address at once and reaching a peer on its own relay.

What a program written for 0.1 may have to change:

- `iroh.live.Live` also needs `std.sys.Fs`, which `std.sys.Host` has: without name servers in the config it reads `/etc/resolv.conf`.
- `iroh.Event` has one more case, `LookupFailed { why }`. It comes only with `Config.lookup`, but a `match` without `_` has to name it.
- `iroh.live.Wire.new` takes one more argument, the contexts to trust: `[]` for the system's roots, as before.

## Benchmarks

Everything here is one Mac talking to itself on 127.0.0.1: no delay, no loss, no real network. Measured on 25 December 2026 on an Apple M5 Pro (18 cores) with macOS 26.7.3 and Blood 0.0.23, at commit `3432f8e`, with other work on the machine stopped.

A cell is the median of six rounds, with the lowest and the highest. Every value comes from newly started processes, ours and iroh's take turns, and each round another one begins. What lies within 10 % reads as level. iroh runs with its defaults: `pkg/iroh/interop` for the endpoints and `iroh-relay` 1.7.0, without its metrics, for the relay, both built with fat LTO and one codegen unit. Every single value is in [`measured.json`](pkg/iroh/speed/measured.json).

Over a relay it hardly matters which of the two relays it is: four of the five rows are level, and in the fifth, the p99 of a key beside a stream, the ranges overlap.

**A key press and its echo, direct** (6 rounds)

On loopback our packets grow to 8,940 bytes and iroh's stop at 1,452. Ethernet and Wi-Fi give both about 1,452, so ours are held to that in the rows beside iroh's. Those marked "loopback only, larger packets" are ours without the limit and say nothing about a real network. Congestion control differs as well, BBR in ours and CUBIC in iroh: the default of each.

| | better | ours | iroh 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|
| a key alone, p50, us | lower | 87 (76 to 89) | 148 (144 to 153) | 0.59 |
| a key alone, p99, us | lower | 146 (131 to 154) | 271 (265 to 298) | 0.54 |
| a key beside a stream, p50, us | lower | 365 (357 to 384) | 3,418 (3,202 to 3,661) | 0.11 |
| a key beside a stream, p99, us | lower | 545 (503 to 571) | 12,630 (11,746 to 14,425) | 0.04 |
| the stream beside it, MB/s | higher | 1,088 (1,083 to 1,095) | 322 (319 to 323) | 3.38 |
| a key alone, p50, us, loopback only, larger packets | lower | 86 (78 to 88) | – | – |
| a key alone, p99, us, loopback only, larger packets | lower | 144 (138 to 159) | – | – |
| a key beside a stream, p50, us, loopback only, larger packets | lower | 372 (370 to 377) | – | – |
| a key beside a stream, p99, us, loopback only, larger packets | lower | 426 (417 to 473) | – | – |
| the stream beside it, MB/s, loopback only, larger packets | higher | 2,933 (2,906 to 2,945) | – | – |

**The same over an https relay: both ends are ours, only the relay changes** (6 rounds)

Packets between the two ends have up to 8,940 bytes here. They travel inside TCP, so Ethernet does not cut them.

| | better | our relay | iroh-relay 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|
| a key alone, p50, us | lower | 179 (133 to 185) | 178 (133 to 184) | level |
| a key alone, p99, us | lower | 295 (270 to 326) | 296 (241 to 325) | level |
| a key beside a stream, p50, us | lower | 360 (339 to 375) | 392 (358 to 399) | level |
| a key beside a stream, p99, us | lower | 534 (516 to 626) | 626 (573 to 733) | 0.85 |
| the stream beside it, MB/s | higher | 1,834 (1,826 to 1,853) | 1,866 (1,820 to 1,900) | level |

**The relay under load from iroh's own clients** (6 rounds)

| | better | our relay | iroh-relay 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|
| http, 16,000-byte packets, Gbit/s | higher | 41 (40 to 41) | 23 (23 to 23) | 1.76 |
| http, 16,000-byte packets, CPU of the relay, ms per Gbit | lower | 24 (24 to 25) | 174 (173 to 175) | 0.14 |
| http, 1,200-byte packets, Gbit/s | higher | 5.93 (5.89 to 5.95) | 1.82 (1.78 to 1.83) | 3.26 |
| http, 1,200-byte packets, CPU of the relay, ms per Gbit | lower | 168 (168 to 169) | 2,111 (2,080 to 2,145) | 0.08 |
| http, memory with 500 idle clients, MB | lower | 3.71 (3.67 to 3.72) | 27 (27 to 27) | 0.14 |
| https, 16,000-byte packets, Gbit/s | higher | 24 (24 to 25) | 19.57 (19.50 to 19.60) | 1.25 |
| https, 16,000-byte packets, CPU of the relay, ms per Gbit | lower | 98 (98 to 100) | 287 (285 to 288) | 0.34 |
| https, 1,200-byte packets, Gbit/s | higher | 4.93 (4.83 to 4.94) | 1.73 (1.72 to 1.74) | 2.85 |
| https, 1,200-byte packets, CPU of the relay, ms per Gbit | lower | 221 (219 to 225) | 2,449 (2,441 to 2,464) | 0.09 |
| https, memory with 500 idle clients, MB | lower | 22 (22 to 22) | 32 (32 to 32) | 0.69 |

**A stream by itself, ours only: a number, not a comparison** (6 rounds)

The first row is held to packets of 1,452 bytes, as on Ethernet and Wi-Fi. "Loopback only" is as above.

| | better | ours |
|---|---|--:|
| 100 MiB direct, MB/s | higher | 1,101 (1,100 to 1,108) |
| 100 MiB direct, MB/s, loopback only, larger packets | higher | 2,967 (2,940 to 2,986) |
| 100 MiB over an http relay, MB/s | higher | 2,637 (2,501 to 2,690) |
| 100 MiB over an https relay, MB/s | higher | 1,852 (1,836 to 1,864) |

To repeat it, with a quarter of an hour in which nothing else runs:

```sh
blood build iroh_speed.main -o target/iroh_speed
(cd pkg/iroh/interop && cargo build --release --locked)
CARGO_PROFILE_RELEASE_LTO=fat CARGO_PROFILE_RELEASE_CODEGEN_UNITS=1 CARGO_PROFILE_RELEASE_STRIP=true \
    cargo install iroh-relay --version =1.7.0 --features server --locked --root target
pkg/iroh/speed/measure.py 6
```

## Tests

```sh
blood test
```

The tests against iroh itself need a small Rust program on iroh 1.7.0 in `pkg/iroh/interop`. Without it they pass and test nothing; with `IROH_INTEROP` set they fail when it is not there:

```sh
(cd pkg/iroh/interop && cargo build --release --locked)
IROH_INTEROP=pkg/iroh/interop/target/release/iroh-interop blood test
```

`pkg/iroh/live/testdata/key.pem` and the private keys inside `vendor/quic/*_tests.blood` and `vendor/quic/fuzz/pipe_fuzz.c` are test keys: they are used on 127.0.0.1 only and protect nothing. Secret scanners report them.

## License

MIT, see [`LICENSE`](LICENSE). Parts come from others and keep their licenses, and the libraries in `vendor/quic/native` are OpenSSL's and ngtcp2's: [`THIRD-PARTY.md`](THIRD-PARTY.md) lists each with its version and license text. Whoever ships a program built with these packages ships those too, and has to pass their notices on.
