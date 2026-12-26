# biroh

[iroh](https://github.com/n0-computer/iroh) 1.7's wire protocol in [Blood](https://github.com/anomalyco/blood): connections between two programs that know each other by a public key, directly over UDP or through a relay.

**Pre-alpha and unaudited. Don't use it to protect anything.** Nobody has reviewed this code. The cryptography comes from OpenSSL and from Blood's `std.crypto` and `tls`, and Blood itself calls the last two unaudited.

**macOS on Apple silicon and Linux on x86-64.** For Linux on arm64 the C libraries have to be built first.

This is not iroh and not from its authors: number zero (N0, INC.) has nothing to do with it. "iroh" names the protocol it speaks.

## Packages

| Package | Folder | What it is |
|---|---|---|
| `iroh` | `pkg/iroh` | keys and ids, the `iroh.Endpoint` service, the relay's frames. No C, and `iroh.Endpoint.Test` connects endpoints in memory for your tests |
| `iroh.live` | `pkg/iroh/live` | `iroh.live.Live`, the service over UDP and relays; `RelayServer`; `DiscoveryServer`; `Reflector` |
| `iroh.wait` | `pkg/iroh/wait` | the same service for tasks that wait: `connect`, `accept`, `read_to_end` and so on return when it is there. No C |
| `quic` | `vendor/quic` | Blood's own `quic` with a patch, ngtcp2 and OpenSSL. Takes the place of Blood's: a program can hold only one of the two |
| `iroh_speed` | `pkg/iroh/speed` | the tool behind the tables below. Its relay lets in whoever brings the fixed token `speed`: it is for measuring on 127.0.0.1, nothing else |

## Adding it

Needs Blood 0.0.23. On a Mac with Apple silicon and on Linux x86-64 nothing has to be built first, the C libraries are in the repository. For Linux arm64 they are not: see [`vendor/quic/README.md`](vendor/quic/README.md#the-c-libraries).

In `package.blood`:

```blood
deps: [
    Dep { name: "iroh", source: .Git { url: "https://github.com/DwieDave/biroh.git", tag: "v0.2.2", path: "pkg/iroh" }, caps: [.Clock, .Net, .Random] }
    Dep { name: "iroh.live", source: .Git { url: "https://github.com/DwieDave/biroh.git", tag: "v0.2.2", path: "pkg/iroh/live" }, caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler], allow_ffi: true }
    Dep { name: "quic", source: .Git { url: "https://github.com/DwieDave/biroh.git", tag: "v0.2.2", path: "vendor/quic" }, caps: [.Clock, .Fs, .Net], allow_ffi: true }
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

### With calls that wait

`iroh.wait` does the same without a loop of your own: a task does the network's work, and the others wait for what they need. It needs one more `Dep`, `iroh.wait` at `pkg/iroh/wait` with the caps of `iroh`. This prints the same line:

```blood
/// One program that asks and answers, with a task for each.
namespace two

priv const ALPN: str = "hello/1"

priv fn answer(node: iroh.wait.Node, peer: iroh.wait.Peer) needs { iroh.Endpoint, iroh.wait.Board } fails { iroh.wait.Error } {
    let s = node.accept_stream(peer.conn)?
    let asked = node.read_to_end(s, 1_024)?
    node.write_all(s, "you asked: ")?
    node.write_all(s, asked.view_of())?
    node.finish(s)?
    // Until the peer has read it and goes.
    let _ = node.closed(peer.conn)?
}

priv fn bound() -> iroh.wait.Node needs { iroh.Endpoint, std.sys.Random } fails { iroh.Error } {
    iroh.wait.Node.bind_new(iroh.Config { alpns: [ALPN.clone()], listen: [std.sys.SocketAddr.localhost(0)] })?
}

pub fn main() -> u8 fails { iroh.Error, iroh.wait.Error, std.Malformed } {
    provide { std.sys.Host, std.tasks.PoolTasks, quic.Native, iroh.live.Live, iroh.wait.Board.Live } {
        let (near, far) = (bound()?, bound()?)
        scope {
            let work = fork { near.work()? }
            defer { let _ = work.join() }
            defer near.shut()
            let its_work = fork { far.work()? }
            defer { let _ = its_work.join() }
            let served = fork { far.serve() { peer => let _ = try answer(far, peer) } }
            defer served.join_ok()
            defer far.shut()
            let peer = near.connect(far.address()?, ALPN)?
            let s = near.open(peer.conn)?
            near.write_all(s, "who is there?")?
            near.finish(s)?
            std.sys.Stdio.eprintln(near.read_to_end(s, 1_024)?.to_str()?)
        }
        0
    }
}
```

- **Every event wakes every task that waits.** That is nothing for a few dozen of them; whoever has hundreds of streams at once, or counts microseconds, is better off with `Endpoint.next` or `Endpoint.work`.
- **`write_all` and `finish` don't say that the peer has it all.** Closing the connection right after them loses what is still on its way. `deliver` in place of `finish` waits until the peer has it, or let the side that reads last close it.
- **One-way streams and datagrams** have calls that wait as well: `open_one_way`, `accept_one_way`, `send_datagram` and `read_datagram`.
- **A call that is given up,** by `with_timeout` or a cancelled task, leaves nothing behind: a dial ends, and a connection that came up at that moment is closed. What `connect` had already returned when the time ran out is up, though, and yours to close. A peer that nobody accepts, though, waits until it goes, as with iroh.
- **`work` fails when the network cannot go on,** and says why. All other calls then get `Ended`.
- **`iroh.Endpoint.set_alpns`** changes the protocols of an endpoint that is bound, for connections that begin after it.

## What works

- **Identity.** Keys are generated, parsed, stored and signed with; ids are read and written in the forms iroh prints (hex, base32, z-base-32).
- **Connections with iroh 1.7.0, both ways,** directly and through its relay or ours, over http and https. Two-way and one-way streams, and datagrams.
- **To know that it got there.** A stream that ends with `Endpoint.deliver` instead of `finish` says so with `Event.Delivered`, or that the peer gave up reading. It is the peer's QUIC that has it all then, which does not say that its app has read it.
- **Which stream goes first.** `Endpoint.set_priority` lets one overtake the others, or keeps it from taking turns with those of the same priority. `Endpoint.set_affinity` binds a stream to one of the paths, the relay for example, or holds it back.
- **Datagrams.** `Endpoint.send_datagram` sends a message that may get lost or overtake another, as long as `ConnStats.max_datagram` allows, which depends on the path. When too many wait to be sent it takes no more until `Event.DatagramWritable`, or drops the oldest if you say so. When too many wait to be read the oldest go. `Config.datagram_send_buffer` and `datagram_receive_buffer` say how many that is.
- **Keys for your own use.** `Endpoint.export_key` gives both ends the same secret bytes for a label and a context, the same ones that iroh's `export_keying_material` gives.
- **Every address at once.** `Endpoint.connect` tries the relay and up to 16 direct addresses side by side, and the first that gets through to the right id is the connection. The peer's app hears of one connection only. Until one has proved the id, no answer counts against the others: a stranger who has one of the addresses by now cannot end the dial. A peer that does not speak the protocol is therefore refused only once every other address has failed, which takes about ten seconds if one of them is silent. If the relay was first and one of the direct addresses works too, the connection moves there, also with a peer that is iroh.
- **The nearest of several relays.** With `iroh.Config.relays` an endpoint asks each one for `/ping` and takes whichever answers fastest: at the start, every five minutes, after `Endpoint.network_changed` and when its relay goes away. It changes only for one that takes at most two thirds of the time, as iroh does, and connections stay where they are.
- **The peer's relay may be another than ours.** An endpoint that has a relay also connects to the one its peer is on, for as long as a connection needs it and a minute more. That relay is dialled without our token and checked as ours is, but for a pinned CA. It stays out of reach if our own goes through a proxy, or if it has no TLS and ours has.
- **Finding a peer by its id.** With `iroh.Config.lookup` an endpoint says where it is at a server that speaks [pkarr](https://pkarr.org), such as [iroh-dns-server](https://github.com/n0-computer/iroh/tree/main/iroh-dns-server), in a record signed with its key, and `Endpoint.connect` needs only an id: it asks that server, and at the same time a name server if `dns` names a domain. What they say is where to knock, never who is there. iroh endpoints with the same server are found, and find ours. Told are the relay and, with `direct`, the IP addresses, the public one among them once somebody outside has named it: every five minutes, and at once when the relay or the public address changes, after `Endpoint.set_relay` and after `Endpoint.network_changed`.
- **From the relay to a direct path and back,** also with iroh. A connection has several paths at once, as iroh's do: both ends exchange their addresses over QUIC and look for a direct path, the fastest one carries the data, and the relay stays open behind it. When the direct path dies with data under way, the relay takes over in well under a second; a quiet connection asks after 5 seconds. A direct path that comes back is found again. Streams carry on, `Event.Moved` tells. A connection that began directly opens the relay as well, if the peer has named one. `Endpoint.paths` lists them all: which one is in use, and for each its round trip and what went there and got lost.
  - Our endpoints before 0.3 had a protocol of their own for this (`punch.blood`, `ff-offer` and `ff-probe`). It is still spoken with them, and with everybody where `iroh.Config.max_paths` is 1.
  - An endpoint that was dialled gives its addresses away only after `Endpoint.trust`, and until then sends nothing to an address that the caller merely names. iroh does both at once.
  - `Endpoint.network_changed` says that the machine's network is another now. Without it, only the silence on a dead path tells.
  - For two endpoints behind different NATs to meet, somebody outside has to tell each its public address. The relay's host does: iroh's by QUIC address discovery, at the port in `iroh.Relay.discovery_port` (7842 unless it was changed), ours with a `DiscoveryServer`, which iroh asks too, or with a `Reflector`, a small STUN server for our endpoints only, named in `reflectors` or `reflector_port`. Where there are several, an endpoint stays with the first that answered until it falls silent: behind some NATs each of them sees another port.
- **Relays with TLS.** An `https://` relay is checked against the system's roots, against those in `iroh.Config.roots` instead, where one that cannot be read refuses the whole list (`iroh.MOZILLA_ROOTS` is the list iroh has built in), or against the one CA whose SHA-256 is in `iroh.Relay.ca_sha256`. The same goes for a lookup server. There is no way to skip that. An `http://` relay gets a token only when it is on this machine and no proxy is in between.
- **Packets as long as the path carries,** up to 8,940 bytes. Probing finds the length, so there is nothing to set. `iroh.Config.max_packet` lowers that maximum, for both directions, since the peer is told.
- **Keys that stay secret from quantum computers.** Peers agree on X25519 with ML-KEM-768 whenever both have it, and on X25519 alone with one that does not, as iroh does. `Event.Connected` says which it was. With `iroh.Config.key_exchange: .PostQuantumOnly` such a peer does not get through, whoever dials.
- **Congestion control to choose.** iroh's default is CUBIC and ours is BBR (v3), because that hardly fills a queue, so that keys stay quick beside a stream: 47 ms instead of 459 where a narrow line has a deep queue (20 Mbit/s, 1.25 MB, below). It costs 0.2 to 3 % of a stream's speed and, on a long line, a late key now and then, see [what does not work](#what-does-not). It also takes more than its share from others where a line's queue is short, see [beside another connection](#beside-another-connection). `iroh.Config.congestion: .Cubic` is iroh's choice.
- **Streams as wide as you allow.** What a stream may hold that its reader has not taken decides how fast it is on a long line: it is at most that much per round trip. It is 1.25 MB, as in iroh, so less than 100 Mbit/s at 100 ms. With a larger `iroh.Config.max_stream_window` it grows up to that while the reader keeps up. That costs memory: a stream that grew and is then left unread can hold that much at the reader's end and as much again at the sender's, and a peer may have 128 streams open.
- **Limits to set.** `iroh.Config` has how many streams of each kind a peer may have open, how much of a connection may wait to be read, when a silent connection is lost and how often a quiet one asks. They count for every connection of an endpoint and stay as they are while it is bound. `Endpoint.set_max_streams`, `set_max_unread` and `set_send_window` change three of them for one connection.
- **A lookup of your own,** in a database, say, or in the local network: `Endpoint.add_address` names more addresses of a peer while a dial is under way, or later, when the connection is on the relay.
- **A loop of your own.** `Endpoint.next` waits and works. An app that waits for other sockets as well takes the poller with `Endpoint.lend` and calls `Endpoint.work`. That one never looks up names, since a resolver can take many seconds: it hands out `Event.LookUp`, and until `Endpoint.found` gets the answer the relay stays down.

## What does not

- **No server unless you name one.** A plain `iroh.Config` has no relay and looks nothing up; `iroh.Config.n0` names number zero's, see below. There is no search in the local network and none in the BitTorrent DHT.
- **Our own IPv6 addresses** are offered only if `listen` names them one by one, or once the relay's host has told the one that `[::]` has to the outside.
- **A `DiscoveryServer` can be filled up.** It has 4,096 places and does not check where a first packet came from, so whoever sends enough of them from made-up addresses takes all places for 10 seconds, again and again. Until that ends no new endpoint learns its public address. The relay goes on.
- **It stays on the relay** between two symmetric NATs, between a symmetric and a port-restricted one, and where UDP is blocked. Everything else about NATs has been tried on loopback only, never across a real one.
- **The system's roots on a Mac** are OpenSSL's (`/etc/ssl`, or the file `SSL_CERT_FILE` names), not the Keychain's.
- **Linux** passes all tests in this repository's CI, on x86-64 and arm64, and has not been measured or used beyond that. For arm64 the C libraries are not here: see [`vendor/quic`](vendor/quic/README.md#the-c-libraries). Windows is not supported.
- **Streams on a line** are 0.2 to 3 % slower than iroh's in every single run: about 1 % over 100 ms, and nearly 3 % over 20 Mbit/s. As far as we know most of that is BBR, which sends a little below the speed it has measured: with `.Cubic` ours were level at 100 ms, 11.29 MB/s against iroh's 11.27, and about 1 % behind at 20 Mbit/s, 2.42 against 2.44 in both tables for that line.
- **A key beside a stream on a long line** is now and then slower than iroh's, and the longer the connection lasts, the likelier that is. At 100 ms and over 12 seconds the slowest of about 113 keys took 103 ms in the median of six runs, iroh's 113, but it took more than 120 in 7 of 46 runs of ours, 123 to 159, and in 1 of 46 of iroh's. Over 40 seconds the slowest took 122 ms (112 to 166), iroh's 114 (112 to 118): more than 120 in 9 of 15 runs, and in none of iroh's. In six runs more with the package as it is now it was 140 ms (106 to 174), more than 120 in 4 of them, with `.Cubic` 112 (112 to 114), iroh's 113 (112 to 118). Most likely that is BBR as well, and a simulation with the same library shows how: ten seconds after the round trip was last shorter than ever before, BBR lets the line run half empty to measure it anew, and a key pressed just then waits, up to 70 ms there. A new shortest round trip, be it by a few microseconds, starts the ten seconds again, so the first late key can come at any time after them. When BBR measures is the last but one test in [`window_tests.blood`](pkg/iroh/live/window_tests.blood); the 70 ms are from six runs of the same simulation over 40 seconds, which no file here holds. The time of every key above 105 ms is known for the 15 runs over 40 seconds and for 14 over 12, see [`measured-40s.json`](pkg/iroh/speed/measured-40s.json). In those of 12 seconds all but one come 10.6 to 11.9 seconds after the stream begins, which fits. In those of 40 seconds the first one does so in 6 of 15, and in the other nine it comes only after 13 to 28 seconds, which fits as well. iroh's come only in the first 0.7 seconds. The runs themselves have not been traced.
- **BBR has weak spots.** When the shortest round trip grows without the address changing, as when a VPN comes up, it is slow for about 10 seconds. Where a line's queue is short, it takes four fifths of the line and leaves a CUBIC connection one, whichever came first. How connections share a line is [simulated](#beside-another-connection). `iroh.Config.congestion: .Cubic` has none of these problems, and makes keys wait behind a stream, where the queue is short the slowest of them longer than iroh's.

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

## Changes since 0.2.1

Nothing to do for whoever uses it, except on Linux arm64: whoever has built the C libraries there has to run `vendor/quic/native.sh` again, since ngtcp2 has changed.

- Two of our own connections with BBR share a line whose queue is deep. On a real line the second one gets 34 to 49 % of it, where before it got 11 to 19 in 46 of 48 starts. That is the third change in [`ngtcp2.patch`](vendor/quic/README.md#the-c-libraries). A connection alone is as fast as before.
- It is now measured [how connections share a line](#beside-another-connection), simulated and on a real one, and what stays unfair: where the queue is short, BBR takes four fifths of the line from a CUBIC connection.
- `iroh.Config.congestion: .Cubic` is measured on the three lines as well, see [the comparison](#benchmarks). BBR stays the default.
- [`vendor/quic/README.md`](vendor/quic/README.md#the-c-libraries) says how new C libraries for Linux get into this repository: CI builds and tests them, and somebody commits them by hand.

## Changes since 0.2.0

Nothing to do for whoever uses it.

- An endpoint with several reflectors asks the one that answered once more, a second later, before it goes to the others: a single lost packet no longer changes our address behind a NAT that shows each of them another port.
- After `network_changed` all reflectors are asked at once, and an answer that was still on its way from the network before does not count.
- The [comparison](#benchmarks) has runs over 40 seconds, in which iroh's slowest key is the better one, and `measure.py` can repeat them.

## Changes since 0.1

New, and nothing to do for whoever does not use it: `Config.relays`, `Config.lookup`, `Config.roots` with `MOZILLA_ROOTS`, `Config.n0`, `Config.key_exchange`, `Relay.discovery_port`, `DiscoveryServer`; dialling every address at once and reaching a peer on its own relay.

What a program written for 0.1 may have to change:

- 0.1 let nobody in without post-quantum key exchange. Now a peer that lacks it gets through with X25519 alone, as with iroh. Whoever relies on the old way sets `key_exchange: .PostQuantumOnly`.
- `Event.Connected` has one more field, `post_quantum`: whether this connection's keys come from the post-quantum exchange. A `match` that names every field without `..` has to name it too.
- `Endpoint.address` and `Event.Address` now have our public address first, once a relay or reflector has told it, and the event comes when it changes.
- `iroh.live.Live` also needs `std.sys.Fs`, which `std.sys.Host` has: without name servers in the config it reads `/etc/resolv.conf`.
- `iroh.Event` has one more case, `LookupFailed { why }`. It comes only with `Config.lookup`, but a `match` without `_` has to name it.
- `iroh.live.Wire.new` takes one more argument, the contexts to trust. An empty list means the system's roots, as before. Since contexts are linear, that is `let none: Vec<quic.ClientTlsCtx> = Vec.new_linear()`, then `none.view_linear()`, and at the end `Vec.drain_with(move none) { move t => t.close() }`.

## Benchmarks

Everything here is one Mac talking to itself on 127.0.0.1, and where a table says "line", through a small program that holds the packets back: no real network. Measured on 25 December 2026 on an Apple M5 Pro (18 cores) with macOS 26.7.3 and Blood 0.0.23, at commit `09278f8`, with ngtcp2 1.27.0 and [`ngtcp2.patch`](vendor/quic/ngtcp2.patch), OpenSSL 3.5.10 and [`openssl.patch`](vendor/quic/openssl.patch), with other work on the machine stopped. The commits since then change nothing on the way that these rows measure.

A cell is the median of six rounds, with the lowest and the highest. Every value comes from newly started processes, ours and iroh's take turns, and each round another one begins. What lies within 10 % reads as level; only the row over 40 seconds gives its 1.07, since iroh was ahead in 12 of those 15 runs. iroh runs with its defaults: `pkg/iroh/interop` for the endpoints and `iroh-relay` 1.7.0, without its metrics, for the relay, both built with fat LTO and one codegen unit. Every single value is in [`measured.json`](pkg/iroh/speed/measured.json).

- **The slowest key on the 100 ms line** is mostly 10 ms quicker than iroh's, but only in the first ten seconds, which is about what the table's runs last. In 7 of 46 such runs (the table's six and 40 more) it was 10 to 45 ms slower instead, and over 40 seconds iroh's is the better one, see the row for that and [what does not work](#what-does-not). The 15 runs over 40 seconds, and the last 14 over 12, were made in the night from 25 to 26 December, with iroh in turns: ours from the same `09278f8` and iroh's with the same 1.7.0, both changed only so that they can run for 40 seconds and say when a late key was pressed. Their values are in [`measured-40s.json`](pkg/iroh/speed/measured-40s.json), together with those of the 26 runs over 12 seconds that came before them; the table's six are in [`measured.json`](pkg/iroh/speed/measured.json). `pkg/iroh/speed/measure.py 15 longer` does the long ones again, in 23 minutes.
- **With `.Cubic` on the 100 ms line** the slowest key takes 112 ms, over 12 seconds and over 40, and the stream carries 11.29 and 11.27 MB/s: both level with iroh. Six runs, in turns with iroh, with the code of v0.2.1. In the same turns ran BBR of v0.2.1 and BBR after the third change to ngtcp2, which made it no slower on any of the three lines, with five runs each at 20 Mbit/s. Every value is in [`measured-cubic.json`](pkg/iroh/speed/measured-cubic.json).
- **Streams on the three lines** read as level, but ours are 0.2 to 3 % behind in every one of the runs: 11.18 against 11.26 MB/s, over 40 seconds 11.13 against 11.31, and twice 2.38 against 2.44.
- **Where the lead comes from:** on loopback not from BBR, since ours is as quick with CUBIC. On the narrow line from BBR and nothing else: with CUBIC a key waits 459 ms in ours and 470 in iroh, with BBR 47.
- **Whoever sets CUBIC** should know that with the short queue the slowest key then takes longer than iroh's, 159 ms (140 to 205) against 141.
- **A window of 10 MB** makes the stream on the 100 ms line eight times as fast, 88 MB/s instead of 11. The sender then needs 21 MB instead of 8, and a reader that stops 17 instead of 7.7.
- **Over a relay** a key beside a stream is quicker with ours, 330 us against 393 in the median and 464 against 654 in the p99, in every round. The other three rows are level.

**A key press and its echo, direct** (6 rounds)

On loopback our packets grow to 8,940 bytes and iroh's stop at 1,452. Ethernet and Wi-Fi give both about 1,452, so ours are held to that in the rows beside iroh's. Those marked "loopback only, larger packets" are ours without the limit and say nothing about a real network. Congestion control differs as well, BBR in ours and CUBIC in iroh: the default of each. The column with CUBIC shows what of the difference is that.

| | better | ours | ours with CUBIC | iroh 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|--:|
| a key alone, p50, us | lower | 90 (76 to 95) | 89 (80 to 92) | 144 (118 to 161) | 0.63 |
| a key alone, p99, us | lower | 154 (139 to 303) | 146 (140 to 345) | 267 (261 to 343) | 0.57 |
| a key beside a stream, p50, us | lower | 354 (352 to 358) | 356 (350 to 399) | 3,416 (3,098 to 3,812) | 0.10 |
| a key beside a stream, p99, us | lower | 538 (455 to 713) | 880 (621 to 1,397) | 12,526 (11,475 to 13,311) | 0.04 |
| the stream beside it, MB/s | higher | 1,096 (1,094 to 1,121) | 1,099 (1,085 to 1,129) | 321 (317 to 324) | 3.41 |
| a key alone, p50, us, loopback only, larger packets | lower | 89 (87 to 91) | – | – | – |
| a key alone, p99, us, loopback only, larger packets | lower | 150 (138 to 162) | – | – | – |
| a key beside a stream, p50, us, loopback only, larger packets | lower | 354 (354 to 357) | – | – | – |
| a key beside a stream, p99, us, loopback only, larger packets | lower | 427 (401 to 487) | – | – | – |
| the stream beside it, MB/s, loopback only, larger packets | higher | 3,046 (3,037 to 3,078) | – | – | – |

**A line of 100 ms there and back** (6 rounds)

Through [`line.c`](pkg/iroh/speed/line.c), which holds every packet for 50 ms each way and loses none. Nor did macOS: a run in which it dropped a packet was done again. A stream carries at most its window per round trip: 12.5 MB/s with the 1.25 MB that ours and iroh start with, 100 MB/s with 10 MB, which is a setting.

| | better | ours | ours, window up to 10 MB | iroh 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|--:|
| a key alone, p50, ms | lower | 100 (100 to 100) | 100 (100 to 100) | 100 (100 to 100) | level |
| a key beside a stream, p50, ms | lower | 100 (100 to 100) | 100 (100 to 100) | 100 (100 to 100) | level |
| a key beside a stream, the slowest, ms | lower | 103 (103 to 133) | 103 (103 to 103) | 113 (112 to 119) | level |
| the same over 40 s instead of 12, 15 runs, ms | lower | 122 (112 to 166) | – | 114 (112 to 118) | 1.07 |
| how many keys that were |  | 114 (113 to 114) | 114 (114 to 114) | 112 (112 to 112) | – |
| the stream beside it after its first 2 s, MB/s | higher | 11.18 (11.07 to 11.20) | 88 (88 to 88) | 11.26 (11.24 to 11.27) | level |
| memory of the reader before anybody calls, MB | lower | 4.84 (4.84 to 4.89) | 4.86 (4.83 to 4.89) | 9.98 (9.94 to 10.00) | 0.49 |
| memory of the reader, most, MB | lower | 6.34 (6.30 to 6.39) | 6.98 (6.92 to 7.23) | 13.01 (12.83 to 13.14) | 0.49 |
| memory of the sender, most, MB | lower | 8.14 (8.11 to 8.20) | 21 (21 to 21) | 15.20 (15.05 to 15.50) | 0.54 |
| memory of the reader when it stops for 3 s, most, MB | lower | 7.71 (7.64 to 8.16) | 17.25 (17.14 to 17.28) | 14.16 (13.98 to 14.25) | 0.54 |
| memory of its sender, most, MB | lower | 8.16 (8.12 to 8.22) | 21 (21 to 21) | 15.06 (14.81 to 15.78) | 0.54 |

**A line of 20 Mbit/s and 40 ms there and back, before which 1.25 MB can wait** (6 rounds)

Through the same program. Where a line is the narrow place, congestion control decides how long the queue before it gets, and a key waits behind it. The queue here is as large as a stream's window, so it never overflows and nothing tells CUBIC to slow down: the case that suits BBR best.

| | better | ours | ours with CUBIC | iroh 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|--:|
| a key alone, p50, ms | lower | 40 (40 to 40) | 40 (40 to 40) | 40 (40 to 40) | level |
| a key beside a stream, p50, ms | lower | 47 (46 to 47) | 459 (327 to 459) | 470 (469 to 473) | 0.10 |
| a key beside a stream, the slowest, ms | lower | 93 (90 to 95) | 475 (469 to 480) | 495 (493 to 495) | 0.19 |
| how many keys that were |  | 220 (218 to 226) | 32 (32 to 39) | 31 (31 to 31) | – |
| the stream beside it after its first 2 s, MB/s | higher | 2.38 (2.38 to 2.38) | 2.42 (2.42 to 2.42) | 2.44 (2.44 to 2.44) | level |
| packets the full queue dropped | lower | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | – |
| packets macOS dropped | lower | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | – |

**The same line, before which 250 kB can wait** (6 rounds)

A queue of 100 ms. What does not fit is dropped, which is what CUBIC goes by.

| | better | ours | ours with CUBIC | iroh 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|--:|
| a key alone, p50, ms | lower | 40 (40 to 40) | 40 (40 to 40) | 40 (40 to 40) | level |
| a key beside a stream, p50, ms | lower | 47 (43 to 47) | 117 (117 to 128) | 120 (120 to 121) | 0.39 |
| a key beside a stream, the slowest, ms | lower | 90 (86 to 93) | 159 (140 to 205) | 141 (141 to 141) | 0.64 |
| how many keys that were |  | 221 (220 to 233) | 99 (96 to 100) | 100 (100 to 100) | – |
| the stream beside it after its first 2 s, MB/s | higher | 2.38 (2.38 to 2.41) | 2.42 (2.42 to 2.42) | 2.44 (2.44 to 2.44) | level |
| packets the full queue dropped | lower | 0.00 (0.00 to 0.00) | 246 (78 to 254) | 355 (354 to 355) | 0.00 |
| packets macOS dropped | lower | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | – |

**The same over an https relay: both ends are ours, only the relay changes** (6 rounds)

Packets between the two ends have up to 8,940 bytes here. They travel inside TCP, so Ethernet does not cut them.

| | better | our relay | iroh-relay 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|
| a key alone, p50, us | lower | 170 (134 to 184) | 182 (154 to 195) | level |
| a key alone, p99, us | lower | 301 (222 to 353) | 316 (268 to 364) | level |
| a key beside a stream, p50, us | lower | 330 (319 to 356) | 393 (388 to 401) | 0.84 |
| a key beside a stream, p99, us | lower | 464 (442 to 498) | 654 (588 to 710) | 0.71 |
| the stream beside it, MB/s | higher | 1,972 (1,943 to 1,988) | 1,958 (1,921 to 1,988) | level |

**The relay under load from iroh's own clients** (6 rounds)

| | better | our relay | iroh-relay 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|
| http, 16,000-byte packets, Gbit/s | higher | 41 (41 to 41) | 23 (23 to 23) | 1.78 |
| http, 16,000-byte packets, CPU of the relay, ms per Gbit | lower | 24 (24 to 25) | 176 (174 to 179) | 0.14 |
| http, 1,200-byte packets, Gbit/s | higher | 5.91 (5.67 to 5.94) | 1.83 (1.82 to 1.83) | 3.24 |
| http, 1,200-byte packets, CPU of the relay, ms per Gbit | lower | 169 (168 to 176) | 2,113 (2,095 to 2,117) | 0.08 |
| http, memory with 500 idle clients, MB | lower | 3.83 (3.80 to 3.83) | 27 (27 to 27) | 0.14 |
| https, 16,000-byte packets, Gbit/s | higher | 25 (25 to 25) | 19.48 (19.39 to 19.54) | 1.28 |
| https, 16,000-byte packets, CPU of the relay, ms per Gbit | lower | 95 (94 to 96) | 287 (285 to 290) | 0.33 |
| https, 1,200-byte packets, Gbit/s | higher | 5.03 (5.00 to 5.05) | 1.72 (1.72 to 1.73) | 2.92 |
| https, 1,200-byte packets, CPU of the relay, ms per Gbit | lower | 213 (212 to 215) | 2,462 (2,441 to 2,474) | 0.09 |
| https, memory with 500 idle clients, MB | lower | 22 (22 to 22) | 32 (32 to 32) | 0.70 |

**A stream by itself, ours only: a number, not a comparison** (6 rounds)

The first row is held to packets of 1,452 bytes, as on Ethernet and Wi-Fi. "Loopback only" is as above.

| | better | ours |
|---|---|--:|
| 100 MiB direct, MB/s | higher | 1,108 (1,106 to 1,116) |
| 100 MiB direct, MB/s, loopback only, larger packets | higher | 3,087 (2,996 to 3,151) |
| 100 MiB over an http relay, MB/s | higher | 2,704 (2,620 to 2,860) |
| 100 MiB over an https relay, MB/s | higher | 1,941 (1,880 to 1,976) |

To repeat it, with 35 minutes in which nothing else runs:

```sh
blood build iroh_speed.main -o target/iroh_speed
cc -O2 -o target/line pkg/iroh/speed/line.c
(cd pkg/iroh/interop && cargo build --release --locked --no-default-features)
CARGO_PROFILE_RELEASE_LTO=fat CARGO_PROFILE_RELEASE_CODEGEN_UNITS=1 CARGO_PROFILE_RELEASE_STRIP=true \
    cargo install iroh-relay --version =1.7.0 --features server --locked --root target
pkg/iroh/speed/measure.py 6
```

`--no-default-features` leaves out iroh's lookup server, which only the tests need and which would count as iroh's memory. The tests want the program built without that flag.

### Beside another connection

How much of a line a connection gets that joins another one. This is a simulation: real connections of this package's `quic`, with ngtcp2's BBR and CUBIC, in made-up time and without sockets. The line carries 100 Mbit/s, 20 ms each way, and its queue drops what does not fit: 0.25 MB are 20 ms of waiting, 2.5 MB are 200. The first sends from the beginning, the second joins after 0.5 to 10.5, 30 to 40 or 180 to 185 seconds, at another moment in each of 250 starts. Its part is counted in its first 15 seconds, and from then on, but not before second 20, for at least 34 seconds. A cell is the median, with the least and the most, in % of the line.

| queue | stream window | the first | who joins | in its first 15 s | after that |
|--:|--:|---|---|--:|--:|
| 0.25 MB | 1.25 MB | BBR | CUBIC | 18 (13 to 33) | 19 (16 to 22) |
| 0.25 MB | 1.25 MB | BBR | BBR | 45 (18 to 64) | 48 (28 to 60) |
| 0.25 MB | 1.25 MB | CUBIC | CUBIC | 33 (16 to 61) | 45 (27 to 66) |
| 0.25 MB | 1.25 MB | CUBIC | BBR | 76 (49 to 83) | 80 (76 to 83) |
| 0.25 MB | 10 MB | BBR | CUBIC | 18 (12 to 35) | 19 (16 to 23) |
| 0.25 MB | 10 MB | BBR | BBR | 48 (20 to 63) | 49 (40 to 56) |
| 0.25 MB | 10 MB | CUBIC | CUBIC | 33 (18 to 58) | 44 (31 to 63) |
| 0.25 MB | 10 MB | CUBIC | BBR | 81 (48 to 87) | 80 (77 to 83) |
| 2.5 MB | 1.25 MB | BBR | CUBIC | 49 (42 to 56) | 53 (50 to 56) |
| 2.5 MB | 1.25 MB | BBR | BBR | 25 (20 to 40) | 44 (37 to 57) |
| 2.5 MB | 1.25 MB | CUBIC | CUBIC | 48 (48 to 48) | 50 (50 to 50) |
| 2.5 MB | 1.25 MB | CUBIC | BBR | 45 (44 to 45) | 47 (46 to 47) |
| 2.5 MB | 10 MB | BBR | CUBIC | 49 (21 to 68) | 44 (30 to 53) |
| 2.5 MB | 10 MB | BBR | BBR | 26 (19 to 42) | 44 (38 to 57) |
| 2.5 MB | 10 MB | CUBIC | CUBIC | 27 (2 to 34) | 38 (19 to 47) |
| 2.5 MB | 10 MB | CUBIC | BBR | 68 (11 to 82) | 56 (39 to 87) |

- **With a short queue BBR is not fair to CUBIC.** It takes four fifths, first or second. It has up to twice the line's content on the way, which such a queue cannot hold, and gives way only when more than 2 % are lost, CUBIC at every loss.
- **With a deep queue and our default window, 1.25 MB,** BBR and CUBIC get about half each, since the windows decide. Of two BBR connections the second gets 44 %. Up to v0.2.1 it was 13, see the third change in [`ngtcp2.patch`](vendor/quic/README.md#the-c-libraries).
- **From 15 seconds on nobody got less than 10 %** in any of these 4,000 starts. Before that a CUBIC that joins a CUBIC can have as little as 2 %.
- **A real line gives the same.** Two connections over sockets and a program that delays, with the same rate, delay and queues and the default window; the share from 15 seconds on. With the short queue a CUBIC that joins our BBR gets 18 % (16 to 22) in 26 starts, and 19 (15 to 22) in 12 since the third change; iroh 20 (15 to 26), a BBR that joins a CUBIC 80 (79 to 83), a CUBIC that joins a CUBIC 45 (31 to 70), 14 starts each. With the deep queue iroh that joins our BBR gets 50 (50 to 50) in 18 starts. Of two BBR the second got 11 to 19 in 46 of 48 starts before the change, 42 and 50 in the other two, and 34 to 49 in 24 since. Every start is in [`beside-line.json`](pkg/iroh/speed/beside-line.json).
- **It is one rate and one delay,** and on every line there are only two connections.

Every value is in [`beside.json`](pkg/iroh/speed/beside.json). `pkg/iroh/speed/beside.py` does it again, in 14 minutes on 12 cores.

## Tests

```sh
blood pkg fetch
blood test
```

The first line gets the packages of Blood that `package.lock` names; once is enough.

The tests against iroh itself need a small Rust program on iroh 1.7.0 in `pkg/iroh/interop`. Without it they pass and test nothing; with `IROH_INTEROP` set they fail when it is not there:

```sh
(cd pkg/iroh/interop && cargo build --release --locked)
IROH_INTEROP=pkg/iroh/interop/target/release/iroh-interop blood test
```

[CI](.github/workflows/ci.yml) does this for every push to `main` and every pull request, with the Rust program, on Linux x86-64, Linux arm64 and macOS on Apple silicon. It uses the C libraries in the repository, only on Linux arm64 those it has just built. On all three it also builds them twice and compares the two, and on Linux x86-64 they have to be those in the repository to the byte. GitHub often has no Mac free and then gives that job up after 15 minutes, so a run may be red for that alone. What counts for a release on macOS is `tools/check-macos.sh`, which does the same steps on a Mac of your own and is stricter about the libraries.

`pkg/iroh/live/testdata/key.pem` and the private keys inside `vendor/quic/*_tests.blood` and `vendor/quic/fuzz/pipe_fuzz.c` are test keys: they are used on 127.0.0.1 only and protect nothing. Secret scanners report them.

## License

MIT, see [`LICENSE`](LICENSE). Parts come from others and keep their licenses, and the libraries in `vendor/quic/native` are OpenSSL's and ngtcp2's: [`THIRD-PARTY.md`](THIRD-PARTY.md) lists each with its version and license text. Whoever ships a program built with these packages ships those too, and has to pass their notices on.
