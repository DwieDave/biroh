# blood-iroh

[iroh](https://github.com/n0-computer/iroh) 1.7's wire protocol in [Blood](https://github.com/anomalyco/blood): connections between two programs that know each other by a public key, directly over UDP or through a relay.

**Pre-alpha and unaudited. Don't use it to protect anything.** Nobody has reviewed this code. The cryptography comes from OpenSSL and from Blood's `std.crypto` and `tls`, and Blood itself calls the last two unaudited.

**macOS on Apple silicon only, so far.** The C libraries for Linux are not in the repository yet.

This is not iroh and not from its authors: number zero (N0, INC.) has nothing to do with it. "iroh" names the protocol it speaks.

## Packages

| Package | Folder | What it is |
|---|---|---|
| `iroh` | `pkg/iroh` | keys and ids, the `iroh.Endpoint` service, the relay's frames. No C, and `iroh.Endpoint.Test` connects endpoints in memory for your tests |
| `iroh.live` | `pkg/iroh/live` | `iroh.live.Live`, the service over UDP and relays; `RelayServer`; `Reflector` |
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
- **From the relay to a direct path and back.** A connection made through the relay looks for a direct path and moves there, and back within about 6 seconds when that path dies. Streams carry on, `Event.Moved` tells. This part is a protocol of our own (`punch.blood`; its messages begin with `ff-offer` and `ff-probe`, and changing those bytes cuts off older versions), so it works between two of our endpoints only. With iroh a connection stays where it began.
  - An endpoint that was dialled gives its addresses away only after `Endpoint.trust`.
  - `Endpoint.network_changed` says that the machine's network is another now. Without it, only the probes notice a dead path.
  - For two endpoints behind different NATs to meet, a `Reflector` has to run beside the relay, named in `iroh.Relay.reflectors` or by its port in `reflector_port`.
- **Relays with TLS.** An `https://` relay is checked against the system's roots, or against the one CA whose SHA-256 is in `iroh.Relay.ca_sha256`. There is no way to skip that. An `http://` relay gets a token only when it is on this machine and no proxy is in between.
- **A loop of your own.** `Endpoint.next` waits and works. An app that waits for other sockets as well takes the poller with `Endpoint.lend` and calls `Endpoint.work`. That one never looks up names, since a resolver can take many seconds: it hands out `Event.LookUp`, and until `Endpoint.found` gets the answer the relay stays down.

## What does not

- **No default relay, no discovery.** There is no relay address built in and no address lookup. You name the relay, and you bring the other side's address.
- **It stays on the relay** between two symmetric NATs, between a symmetric and a port-restricted one, and where UDP is blocked. Everything else about NATs has been tried on loopback only, never across a real one.
- **Roots on a Mac** are OpenSSL's (`/etc/ssl`, or the file `SSL_CERT_FILE` names), not the Keychain's.
- **Linux** compiles from the same sources but has not been tried with this repository. Windows is not supported.
- **One stream** carries at most 1.25 MB that its reader has not taken, about 100 Mbit/s at a round trip of 100 ms.
- **BBR instead of CUBIC.** Congestion control is ngtcp2's BBR, which keeps keys quick beside a stream. When the shortest round trip grows without the address changing, as when a VPN comes up, it is slow for about 10 seconds. Beside a CUBIC connection it gives way where the line has a deep queue.

### Proxies

The packages read no proxy variables: `HTTPS_PROXY` and its like do nothing here, and without a word from you a relay is dialled directly. If a relay has to be reached through an HTTP proxy, say so in `iroh.Relay.proxy`: the proxy's host and port, whether it is spoken to over TLS, and in `hello` the whole CONNECT request it gets first, with a login if it wants one. The package sends that, waits for a 2xx and goes on inside the tunnel; any other answer comes back as `Event.RelayFailed`, with the reason as text and as data. Direct paths are UDP and go past the proxy.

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

## Benchmarks

Measured before v0.1.0; the tables are not here yet. `pkg/iroh/speed/measure.py` makes them.

## Tests

```sh
blood test
```

The tests against iroh itself need a small Rust program on iroh 1.7.0 in `pkg/iroh/interop`. Without it they pass and test nothing; with `IROH_INTEROP` set they fail when it is not there:

```sh
(cd pkg/iroh/interop && cargo build --release --locked)
IROH_INTEROP=pkg/iroh/interop/target/release/iroh-interop blood test
```

`pkg/iroh/live/testdata/key.pem` and the private keys inside `vendor/quic/*_tests.blood` are test keys: they are used on 127.0.0.1 only and protect nothing. Secret scanners report them.

## License

MIT, see [`LICENSE`](LICENSE). Parts come from others and keep their licenses, and the libraries in `vendor/quic/native` are OpenSSL's and ngtcp2's: [`THIRD-PARTY.md`](THIRD-PARTY.md) lists each with its version and license text. Whoever ships a program built with these packages ships those too, and has to pass their notices on.
