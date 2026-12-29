# Connections

How biroh connects, what you can set, and where it stops. The settings are fields of `iroh.Config`, and the calls belong to `iroh.Endpoint`.

## Packages

| Package | Folder | What it is |
|---|---|---|
| `iroh` | `pkg/iroh` | Keys, ids and the `iroh.Endpoint` service. No C. `iroh.Endpoint.Test` connects endpoints in memory, for your tests |
| `iroh.live` | `pkg/iroh/live` | `iroh.live.Live`, the service over UDP and relays, and the servers `RelayServer`, `DiscoveryServer` and `Reflector` |
| `iroh.wait` | `pkg/iroh/wait` | The same calls for tasks: each returns when what it asks for is there |
| `iroh_speed` | `pkg/iroh/speed` | The tool behind the [benchmarks](benchmarks.md). Its relay lets in whoever sends the fixed token `speed`, so use it on 127.0.0.1 only |

## Keys and ids

An endpoint's id is its public key. biroh generates, parses and stores keys and signs with them. It reads and writes ids in the forms iroh prints: hex, base32 and z-base-32.

## Dialling

- `connect` tries the relay and up to 16 direct addresses at once. The first that reaches the right id becomes the connection, and the peer's app sees only that one.
- A wrong answer from one address doesn't stop the others, so a stranger at an old address can't end the dial. The price: a peer that doesn't speak your protocol is refused only after every other address has failed. That takes about ten seconds if one of them is silent.
- If the relay was first and a direct address works too, the connection moves there. This also works with iroh.
- `Event.Connected` says who the peer is.

## From the relay to a direct path

A connection has several paths at once, as in iroh. Both ends exchange their addresses and look for a direct path, the fastest one carries the data, and the relay stays open behind it. Streams carry on, and `Event.Moved` tells you. What the peer sends over the new path can come before it: the order of `Event.Opened` and `Event.Moved` is not promised, so don't throw other events away while you wait for one.

- When the direct path dies with data under way, the relay takes over in well under a second. A quiet connection asks after 5 seconds.
- `paths` lists every path, with its round trip and what it carried and lost.
- An endpoint that was dialled gives its addresses away only after you call `trust`, and until then sends nothing to an address that the caller merely names. iroh does both at once.
- `add_address` names more addresses of a peer that you found out yourself, during a dial or later.
- Endpoints before 0.3 have messages of their own for this (`punch.blood`), which begin with `ff-offer` and `ff-probe`. We still speak them with those, and with everybody if `max_paths` is 1.
- An iroh app that echoes datagrams keeps a biroh 0.2 endpoint on the relay: it sends those messages back too.
- An endpoint notices within about 5 seconds that the machine moved to another network. Call `network_changed` if the system tells you sooner, or if you turned `watch_network` off.
- Behind home routers (NAT), somebody outside has to tell each endpoint its public address. See [public addresses](relays.md#public-addresses).
- The connection stays on the relay between two symmetric NATs, between a symmetric and a port-restricted one, and where UDP is blocked.
- We have tried all of this on one machine only, never across real routers.

### How often biroh looks

Whoever dialled looks for a direct path, in rounds.

- A round begins at once when your own addresses or your relay change.
- It also begins at once when the peer names a new address or the last direct path is lost, but only four times in the life of a connection. After that such a round waits until 5 seconds have passed since the last one. When your own machine changes networks, the four are there again.
- If a round finds no good path, one more follows after 5 seconds, then one every 60 seconds. Good means 10 ms there and back or less.
- A peer that names more than 64 addresses between two rounds waits a minute for the next.

## Who may come in

With `ask_first` nobody gets a connection before your app says so. Every caller comes as the event `Knocking`, with its protocols and either its address or, through the relay, its id. The relay vouches for that id. The caller itself hasn't proved it yet. Answer with `answer_knock`:

- `Accept` lets it in, with settings and protocols of its own if you like.
- `Refuse` tells it no at once. `Ignore` tells it nothing.
- `Retry` makes it prove its address first. It then knocks again, with `proved` set. Each caller can be asked once, through the relay too.

One dial may knock several times, once for each of your addresses and once through the relay. It is enough to accept one.

**Answer soon.** After 10 seconds biroh gives up a knock without a word to the caller, and biroh's own callers have given up by then too. That is too short to ask a person. Let the caller in and ask then, or refuse and call back later.

**When too many wait.** At most `max_waiting` callers wait, 1,024 unless you change it, and together they hold 16 MiB at most. When it is full, the oldest knock of whoever holds the most is refused to make room for somebody who holds less. If nobody holds more than the newcomer, the newcomer is refused. Callers through the relay are sure of half, and so are callers that come directly. Somebody whose address isn't proved pushes nobody out and has to prove it first. Up to 64 of those may wait, so keep `max_waiting` above 64.

**Strangers on an open relay can still fill its half.** Ids cost nothing on a relay that lets in anybody. A stranger with many of them can take every place that is for the relay, and new callers there are refused until you answer or ignore some. Use a relay that asks who comes if that matters to you.

With `give_tokens` a caller that came directly gets two tokens after the handshake. With one of them it needn't prove its address the next time. Each works once, for two weeks at most, and only until your endpoint closes.

## Finding a peer by its id

With `lookup` set, an endpoint publishes where it is on a server that speaks [pkarr](https://pkarr.org), such as [iroh-dns-server](https://github.com/n0-computer/iroh/tree/main/iroh-dns-server). It signs the record with its key. `connect` then needs only an id. It asks that server, and also a name server if `dns` names a domain.

- A lookup says where to knock, never who is there. The peer still has to prove its id.
- iroh endpoints that use the same server are found, and find ours.
- The record holds the relay. With `direct` it also holds the IP addresses, the public one among them once it is known.
- It is published every five minutes, and at once when the relay or the public address changes, after `set_relay` and after `network_changed`.
- **Your app can look up peers too.** With `own_lookup` a dial by id also asks it, with the event `Seek`, and `known` is the answer. Lookup servers get ten seconds. Your app gets as long as it needs, so a dial to somebody it never answers for waits until you close it.
- **How well each lookup works** is in `lookup_counts`: how often each server, and your app, said where a peer is, and how often not.
- **A peer you were just connected to** needs no lookup. For a minute after the last connection, incoming ones too, its id alone also dials the addresses and the relay that the connection used.

Without `lookup` nothing is looked up. There is no search in the local network and none in the BitTorrent DHT.

## Relays

A plain `iroh.Config` has no relay.

- With several `relays`, an endpoint asks each for `/ping` and takes the fastest. It asks at the start, every five minutes, after `network_changed` and when its relay goes away. It changes only to one that needs at most two thirds of the time, as iroh does. Existing connections stay where they are.
- The peer may be on another relay. An endpoint that has a relay itself connects to the peer's too, for as long as a connection needs it and a minute more. It sends no token there and checks the certificate as usual, except for a pinned CA.
- That other relay is out of reach if your own goes through a proxy, or if it has no TLS and yours has.

[Relays](relays.md) covers certificates, proxies, the public relays and running your own.

## Streams and datagrams

- `open` opens a stream that both sides write to, `open_one_way` one that only you write to.
- Read every stream that a peer opens to its end, or end it with `stop`. One that is left lying takes one of the peer's `max_streams` places for as long as the connection lives.
- `deliver` instead of `finish` lets you know when the peer has everything. Its QUIC has it then, which doesn't say that its app has read it.
- `set_priority` lets one stream overtake the others, or keeps it from taking turns. `set_affinity` binds a stream to one path, or holds it back.
- `send_datagram` sends a message that may get lost, up to `ConnStats.max_datagram` bytes, which depends on the path. When too many wait it takes no more until `Event.DatagramWritable`, or drops the oldest if you say so.
- `export_key` gives both ends the same secret bytes, for keys of your own. iroh's `export_keying_material` gives the same.

## Post-quantum keys

Peers agree on X25519 with ML-KEM-768 if both have it, and otherwise on X25519 alone, as iroh does. The first also protects recorded traffic from a future quantum computer. `post_quantum` in `Event.Connected` says which one it was. `key_exchange: .PostQuantumOnly` refuses peers without it, whoever dials.

## Settings

Most are in `iroh.Config` and count for every connection of an endpoint: how many streams a peer may open (`max_streams`, `max_one_way_streams`), how much may wait unread (`max_unread`) or unsent (`send_window`), when a silent connection is lost (`idle_ms`, `keep_alive_ms`; every five seconds without news wake the device, as with iroh, so a phone on its battery may want more), the first packets (`first_rtt_ms`, `first_packet`, `find_packet_size`) and room for datagrams (`datagram_send_buffer`, `datagram_receive_buffer`). `set_max_streams`, `set_max_unread` and `set_send_window` change three of them for one connection that is up.

## Speed settings

- **`congestion`** decides how fast a connection sends. The default is `.Cubic`, as in iroh. It sends more until something is lost, so it fills a line's queue, and short messages wait behind a large transfer. `.Bbr` (v3) hardly fills the queue and keeps them quick. In exchange the transfer was slower than iroh's on lines of 20 Mbit/s, by 2 to 6 % in [our runs](benchmarks.md#a-message-during-a-large-transfer), except where the queue is very short: there it is much faster. 0.2's BBR also took [more than its share](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md#sharing-a-line) of a line with a short queue. We haven't measured that again.
- **`max_stream_window`** is how much a stream may hold that its reader hasn't taken yet. A stream carries at most that much per round trip. The default is 1.25 MB, as in iroh: less than 100 Mbit/s at 100 ms. A larger value lets it grow while the reader keeps up. It costs memory: a stream that grew and is then left unread can hold that much at each end, and a peer may have 128 streams open.
- **`max_packet`** lowers the longest packet, in both directions. You rarely need it: biroh probes what the path carries, up to 8,940 bytes.

## Your own event loop

`next` waits and does the work. If your app waits for other sockets too, take the poller with `lend` and call `work` instead. `work` never looks up names, because a resolver can take many seconds. It hands you `Event.LookUp`, and the relay stays down until you pass the answer to `found`.

## iPhone

For iOS 17.4 or later, on arm64, and for its simulator. CI builds and links [an example](../examples/ios/build.sh) for both. It is not run there.

- `blood build PACKAGE --emit staticlib --target ios-arm64` makes an archive of your package with biroh in it, and `ios-sim-arm64` one for the simulator. Link it with the two libraries of OpenSSL in `ios/lib` (or `ios-sim/lib`) of the folder that `blood pkg info bquic.native` names.
- There is no `main`: provide `iroh.live.Live` inside the function that your app calls.
- `std.sys.Host` isn't there. Provide the services that `Live` needs one by one, as [the example](../examples/ios/ios.blood) does.
- **Name whom to trust.** iOS has no folder of certificates that OpenSSL could read, so with the defaults every relay and lookup server with https is refused. Set `roots: .Some(iroh.MOZILLA_ROOTS)` or your own list in `iroh.Config`, or the relay's `ca_sha256`. `iroh.Config.n0` does it for you. A proxy that is itself spoken to over TLS always needs the system's roots, so it can't be used there.

## Memory after many callers

An endpoint keeps the room that it once needed for connections open at the same time. At most 1,024 can be open, so it stops growing there. With `give_tokens` it also remembers up to 65,536 used tokens, about 2 MB. The number of callers that came and went doesn't matter.

On macOS the resident size (RSS) stays near its peak, because the system leaves freed pages with the process. Look at the footprint instead, which `footprint` and `vmmap --summary` show.

## Other limits

- With a socket at `[::]` an endpoint offers one IPv6 address by itself, the one from which the system would send. iroh offers all. Name the others in `listen`.
- Linux has passed the tests in CI, on x86-64 and arm64. We haven't measured or used it beyond that.
