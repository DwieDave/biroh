# Changes

## 0.3.0

**Short messages now wait longer behind a large transfer, unless you set BBR.** The default for `congestion` is `.Cubic`, as in iroh, and no longer `.Bbr`. On a line of 20 Mbit/s and 40 ms with a long queue, a message sent during a transfer of 40 seconds came back after 456 ms in the median, with v0.2.2 after 107. The slowest took 569 ms instead of 283. The transfer itself was 4 % faster. That was on a busy Mac with a simulated line, on 26 December 2026. This brings the old way back, and [this is what it trades](connections.md#speed-settings):

```blood
iroh.Config { alpns: ["example/1"], congestion: .Bbr }
```

With it, the median message comes back 10 % sooner on that line than with 0.2.2, and the transfer is as fast. **On a line of 100 ms the transfer with `.Bbr` is slower than with 0.2.2:** by 4.8 % over 40 seconds, in 19 of 20 pairs of runs, and by 6.4 % over 12 seconds, in 26 of 30.

The new default against 0.2.2's, on the other lines we measured:

- 100 ms: the transfer is 2 to 4 % faster, and messages take as long.
- 20 Mbit/s with a short queue: the transfer is 4 % faster, and the median message takes 10 to 17 % longer.
- 20 Mbit/s with a very short queue, 20 packets: the transfer is 26 % slower, in 29 of 30 pairs, and the median message comes back 5 % sooner.

QUIC is now [bquic](https://github.com/DwieDave/bquic), written in Blood. ngtcp2 and the package `quic` are gone.

New:

- **Several paths at once,** as iroh has them. A connection finds a direct path also with an iroh peer, and keeps the relay behind it.
- **Datagrams and one-way streams,** both ways with iroh.
- `deliver` ends a stream and `Event.Delivered` says when the peer has all of it.
- `set_priority` and `set_affinity`: which stream goes first, and on which path.
- **A relay on several threads:** `RelayServer.run(threads)`, see [running your own](relays.md#running-your-own). `step` works as before.
- `iroh.wait`: calls that return when what they ask for is there, for tasks.
- `stats`, `paths` and `relays` tell how a connection, each of its paths and each relay is doing.
- More to set, for all connections or for one that is up: see [settings](connections.md#settings).
- `export_key`, `add_address`, `set_alpns`. `close_conn` also gives up a dial.

What a program written for 0.2 has to change:

- The `Dep` and `Grant` lines, see the [README](../README.md#add-it).
- `quic.Native` is `bquic.native.Native`.
- `iroh.Event` has more cases: `OpenedOneWay`, `Delivered`, `Datagram` and `DatagramWritable`. A `match` without `_` has to name them.
- A layer of your own for `iroh.Endpoint` has to have the new calls.

Known faults, which 0.3.1 mends with bquic 0.1.1:

- Whoever sees the packets on the way can end the connection within some hundred milliseconds after one of its paths was closed. They ask the peer for a reset with the closed path's id, from an address of their own, and put it behind an id in use. It costs the connection, no data and no keys, and doesn't happen without an attacker.
- A peer can have more streams lie unread at your end than `max_streams` says. It gets room for a new one when the old one has arrived, not when it was read.
- A write can hang for good if the peer's window for all streams together is under about 18,200 bytes. Rust iroh's defaults never set that.
- When the network goes away while data is under way, a connection with two paths can keep one core busy for some seconds, up to half a minute, until it counts as lost.

## 0.2.2

Nothing to do for whoever uses it, except on Linux arm64: whoever has built the C libraries there has to run `vendor/quic/native.sh` again, since ngtcp2 has changed.

- Two of our own connections with BBR share a line whose queue is deep. On a real line the second one gets 34 to 49 % of it, where before it got 11 to 19 in 46 of 48 starts. That is the third change in [`ngtcp2.patch`](https://github.com/DwieDave/biroh/blob/v0.2.2/vendor/quic/README.md#the-c-libraries). A connection alone is as fast as before.
- It is now measured [how connections share a line](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md#sharing-a-line), simulated and on a real one, and what stays unfair: where the queue is short, BBR takes four fifths of the line from a CUBIC connection.
- `iroh.Config.congestion: .Cubic` is measured on the three lines as well, see [the comparison](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md). BBR stays the default.
- [`vendor/quic/README.md`](https://github.com/DwieDave/biroh/blob/v0.2.2/vendor/quic/README.md#the-c-libraries) says how new C libraries for Linux get into this repository: CI builds and tests them, and somebody commits them by hand.

## 0.2.1

Nothing to do for whoever uses it.

- An endpoint with several reflectors asks the one that answered once more, a second later, before it goes to the others: a single lost packet no longer changes our address behind a NAT that shows each of them another port.
- After `network_changed` all reflectors are asked at once, and an answer that was still on its way from the network before does not count.
- The [comparison](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md) has runs over 40 seconds, in which iroh's slowest key is the better one, and `measure.py` can repeat them.

## 0.2.0

New, and nothing to do for whoever does not use it: `Config.relays`, `Config.lookup`, `Config.roots` with `MOZILLA_ROOTS`, `Config.n0`, `Config.key_exchange`, `Relay.discovery_port`, `DiscoveryServer`; dialling every address at once and reaching a peer on its own relay.

What a program written for 0.1 may have to change:

- 0.1 let nobody in without post-quantum key exchange. Now a peer that lacks it gets through with X25519 alone, as with iroh. Whoever relies on the old way sets `key_exchange: .PostQuantumOnly`.
- `Event.Connected` has one more field, `post_quantum`: whether this connection's keys come from the post-quantum exchange. A `match` that names every field without `..` has to name it too.
- `Endpoint.address` and `Event.Address` now have our public address first, once a relay or reflector has told it, and the event comes when it changes.
- `iroh.live.Live` also needs `std.sys.Fs`, which `std.sys.Host` has: without name servers in the config it reads `/etc/resolv.conf`.
- `iroh.Event` has one more case, `LookupFailed { why }`. It comes only with `Config.lookup`, but a `match` without `_` has to name it.
- `iroh.live.Wire.new` takes one more argument, the contexts to trust. An empty list means the system's roots, as before. Since contexts are linear, that is `let none: Vec<quic.ClientTlsCtx> = Vec.new_linear()`, then `none.view_linear()`, and at the end `Vec.drain_with(move none) { move t => t.close() }`.
