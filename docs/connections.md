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

**Don't run one key in two places at once,** except for as long as a move takes. Whoever sees the packets of one place can end its connections with what the other answers. They can't read or say anything that way. The reason is that biroh derives from the key how it tells a peer "I no longer have your connection". So a peer hears that at once after a restart, which iroh can't do. `Event.SameKey` tells you when another endpoint with your key is at your relay: it gets your packets then, and you get them again when it leaves.

**Never sign 16 bytes that somebody else chose** with `SecretKey.sign`. They could let that person into a relay as you. Put words of your own before them.

## Dialling

- `connect` tries the relay and up to 16 direct addresses at once. The first that reaches the right id becomes the connection, and the peer's app sees only that one.
- A wrong answer from one address doesn't stop the others, so a stranger at an old address can't end the dial. The price: a peer that doesn't speak your protocol is refused only after every other address has failed. That takes about ten seconds if one of them is silent.
- If the relay was first and a direct address works too, the connection moves there. This also works with iroh.
- `Event.Connected` says who the peer is.

## From the relay to a direct path

A connection has several paths at once, as in iroh. Both ends exchange their addresses and look for a direct path, the fastest one carries the data, and the relay stays open behind it. Streams carry on, and `Event.Moved` tells you. What the peer sends over the new path can come before it: the order of `Event.Opened` and `Event.Moved` is not promised, so don't throw other events away while you wait for one.

- When the direct path dies, the relay takes over after about 0.4 seconds, however often your app sends, and after some 2 seconds if a round trip takes 300 ms. Those are the times of our simulated network. A quiet connection asks after 5 seconds. A peer with biroh 0.4.10 or older (bquic before 0.3.13) that keeps sending can go on into the dead path for up to 15 seconds.
- If messages arrive over the relay while your side still counts on the direct path and has nothing under way there, it asks that path at once, every 5 seconds at most.
- `paths` lists every path, with its round trip and what it carried and lost.
- An endpoint that was dialled gives its addresses away only after you call `trust`, and until then sends nothing to an address that the caller merely names. iroh does both at once.
- `add_address` names more addresses of a peer that you found out yourself, during a dial or later.
- Endpoints before 0.3 have messages of their own for this (`punch.blood`), which begin with `ff-offer` and `ff-probe`. We still speak them with those, and with everybody if `max_paths` is 1.
- An iroh app that echoes datagrams keeps a biroh 0.2 endpoint on the relay: it sends those messages back too.
- An endpoint notices within about half a second that the machine moved to another network, or within about 5 where the system refuses to tell. Call `network_changed` if the system tells you sooner, or if you turned `watch_network` off. Call it once per change, not on a timer: each call starts the count of tries on every path anew, so a dead path is never given up if you call it again and again.
- Behind home routers (NAT), somebody outside has to tell each endpoint its public address. See [public addresses](relays.md#public-addresses).
- The connection stays on the relay between two symmetric NATs, between a symmetric and a port-restricted one, and where UDP is blocked.
- We have tried all of this on one machine only, never across real routers.

### How often biroh looks

Whoever dialled looks for a direct path, in rounds.

- A round begins at once when your own addresses or your relay change.
- It also begins at once when the peer names a new address or the last direct path is lost, but only four times in the life of a connection. After that such a round waits until 5 seconds have passed since the last one. When your own machine changes networks, the four are there again.
- If your machine changes networks within seconds of connecting, the direct path can take up to 5 seconds to come back. That is so only if the peer you called runs biroh 0.4.7 or older (bquic before 0.3.11), which lets a sixth round wait. A relay carries the connection meanwhile.
- Without a relay a connection goes on when the side that dialled changes networks, if the other side can be reached without help, so not behind a home router. If the new network lacks the address family in use, IPv4 or IPv6, the caller needs an address of the other family. If the side that was called has called `trust`, the caller has the addresses which that side knows of. A server behind a forwarded port or another public address knows that one only if you name it in `external` or a relay's address discovery tells it. If the caller dialled it, or your app gave it to the connection with `add_address`, it is tried a second after the others. If that side hasn't called `trust`, the caller tries those it dialled and those your app gave it with `add_address`, as many at once as there is room for: seven if both sides have 8 `max_paths`, one less with a relay. If all of these lead nowhere the connection ends, so name the likeliest first. When the side that was called moves behind a router, the connection ends: on that side after `idle_ms`, 30 seconds unless you set it, on the other up to twice as late.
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

**How many may be connected.** Others can have `max_connections` connections open to an endpoint at once, 1,024 unless you change it, and one peer `max_connections_each` of them, 64. Handshakes have places of their own beside these. One more connection of a peer that has its share is closed once its id is proved, and the peer's app gets `Closed` with code 0 and `too many connections`. When all are taken, whoever comes gets no answer until one ends. `refused` in `counters` says how many were closed after they proved their id, not how many got no answer.

**An id costs nothing,** so the share of one peer holds back a peer that forgets to close, and not somebody who makes a new id for each connection. If you know who may connect, close everybody else at their `Event.Connected`, before you do anything for them. Their place is free again at once.

With `give_tokens` a caller that came directly gets two tokens after the handshake. With one of them it needn't prove its address the next time. Each works once, for two weeks at most, and only until your endpoint closes.

## Addresses and networks

We have tried this section against 127.0.0.1 and our own test routers only: no real router, no real change of network or sleep.

- **`listen`** names addresses that must be there. If one is refused, `bind` fails, except `[::]` beside another one on a machine without IPv6. **`listen_if`** names addresses that may be missing. They are tried again at every change of network. If you name addresses and none can be had, `bind` fails. Without any the endpoint is reachable through its relay only.
- **A socket that dies** is made anew on its port, or on another if somebody has taken that one. `Event.Address` says so. Meanwhile the relay carries on.
- **With several sockets of one family** an answer leaves by the one that the question came to. To a new address, the one sends from which the system would.
- **`external`** names addresses at which others reach you and that nobody here can find out, as with a port you forwarded by hand. `add_external` and `remove_external` change them later. Peers and lookup servers hear of them. Nobody checks whether they work.
- **`watch_network`** is on unless you turn it off. The system tells the endpoint when an address or a route changes. In case that got lost, the endpoint also compares its IPv4 addresses once a minute, if it is awake anyway. Where the system refuses, the endpoint looks at the machine's addresses every 5 seconds. Nothing is sent for it. After a change or a sleep it makes its sockets anew, looks for peers and relays again and asks the router again. The app gets an `Event.Address` if the addresses are others than before.
- **`port_mapping`** is off unless you turn it on. It asks your router to pass one UDP port on to the endpoint, with UPnP, PCP or NAT-PMP, for the first IPv4 socket at `0.0.0.0`. The router sees your local address, the port and the name "biroh". The endpoint gives the port back when it closes. Any machine in your network can answer in the router's place. biroh finds the router by UPnP's search, so one that has it switched off isn't found.
- **`report`** says what is known of the network: whether UDP gets through, your public address, the router's port, and whether a login page answers in the place of others (`captive`). Behind a proxy `captive` is always `.None`.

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

- With several `relays`, an endpoint takes the fastest. It measures at the start, every five minutes, after a change of network and when its relay goes away: by QUIC where `discovery_port` is set, and by HTTP(S) after 200 ms where nothing came. The best time of the last five minutes counts. It changes only to one that needs at most two thirds of the time, and never to one that only QUIC reaches. Existing connections stay where they are.
- The peer may be on another relay. An endpoint that has a relay itself connects to the peer's too, for as long as a connection needs it and a minute more. It sends no token there and checks the certificate as usual, except for a pinned CA.
- That other relay is out of reach if your own goes through a proxy of its own and `Config.proxy` names none, or if it has no TLS and yours has.
- `add_relay` and `remove_relay` change the list while the endpoint runs. `set_relay` moves connections from the old relay to the new one, whether or not the peer is there.
- **A relay that falls silent** is asked after 15 seconds and has 5 to answer. After a change of network it is asked at once.
- **When the peer's relay stays away,** a connection goes on through another relay of that peer: after about a second if the first refuses or closes, after about 23 if it falls silent. Your app or a lookup must have named that other relay. One that the peer moved to since isn't known.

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

## Coming back to a peer

Whoever calls a peer gets a ticket for the next call, as with iroh. With it both ends agree on new keys as always, but neither signs anything, so the connection is there sooner. It happens by itself, and nothing is sent early: that is [`take_early`](../pkg/iroh/endpoint.blood), which stays off unless you turn it on. A ticket that is too old, or that a peer no longer knows, leads to an ordinary handshake.

- **Whoever watches the line** can tell from the first packet that the caller has a ticket, so that the two spoke before. The ticket doesn't say from which connection it came: it was encrypted when it was given, and each is shown once.
- **The peer** knows us by our id anyway.
- **Whoever steals a ticket from the memory of an endpoint** can pass for that endpoint at this one peer, and for the peer at that endpoint, until it runs out. With biroh that is two hours after both last signed, however often somebody came back since. The endpoint's key lies in the same memory, and with it they can do more.
- **If you turn somebody away, do it by the id** in `Event.Connected` or `Event.Knocking`, every time. It is there after a ticket too.

`tickets` says how many are kept, 256 unless you change it. They are gone when the endpoint closes. With `tickets: 0` an endpoint keeps none, and gives none unless `take_early` is on. An endpoint that is called remembers its last 256 tickets, and whoever comes back with an older one makes an ordinary handshake.

## Settings

Most are in `iroh.Config` and count for every connection of an endpoint: how many streams a peer may open (`max_streams`, `max_one_way_streams`), how much may wait unread (`max_unread`) or unsent (`send_window`), when a silent connection is lost (`idle_ms`, `keep_alive_ms`; every five seconds without news wake the device, as with iroh, so a phone on its battery may want more), the first packets (`first_rtt_ms`, `first_packet`, `find_packet_size`) and room for datagrams (`datagram_send_buffer`, `datagram_receive_buffer`). `set_max_streams`, `set_max_unread` and `set_send_window` change three of them for one connection that is up.

## Speed settings

- **`congestion`** decides how fast a connection sends. The default is `.Cubic`, as in iroh. It sends more until something is lost, so it fills a line's queue, and short messages wait behind a large transfer. `.Bbr` (v3) hardly fills the queue and keeps them quick. In exchange the transfer was slower than iroh's on lines of 20 Mbit/s, by 2 to 6 % in [our runs](benchmarks.md#a-message-during-a-large-transfer), except where the queue is very short: there it is much faster. 0.2's BBR also took [more than its share](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md#sharing-a-line) of a line with a short queue. We haven't measured that again.
- **`max_stream_window`** is how much a stream may hold that its reader hasn't taken yet. A stream carries at most that much per round trip. The default is 1.25 MB, as in iroh: less than 100 Mbit/s at 100 ms. A larger value lets it grow while the reader keeps up. It costs memory: a stream that grew and is then left unread can hold that much at each end, and a peer may have 128 streams open.
- **`max_packet`** lowers the longest packet, in both directions. You rarely need it: biroh probes what the path carries, up to 8,940 bytes.

## Your own event loop

`next` waits and does the work. If your app waits for other sockets too, take the poller with `lend` and call `work` instead. Give your sockets tokens larger than `iroh.WAKE` and smaller than `iroh.OURS`: all others are the endpoint's, and you never hear of a socket that has one. `work` never looks up names, because a resolver can take many seconds. It hands you `Event.LookUp`, and the relay stays down until you pass the answer to `found`.

## iPhone

For iOS 17.4 or later, on arm64, and for its simulator. CI builds and links [an example](../examples/ios/build.sh) for both. It is not run there.

**Not tried on a real iPhone:** that the system tells the endpoint when the network changes. If your app watches the network itself, for example with `NWPathMonitor`, call `network_changed` when it reports a change.

- `blood build PACKAGE --emit staticlib --target ios-arm64` makes an archive of your package with biroh in it, and `ios-sim-arm64` one for the simulator. Link it with the two libraries of OpenSSL in `ios/lib` (or `ios-sim/lib`) of the folder that `blood pkg info bquic.native` names.
- There is no `main`: provide `iroh.live.Live` inside the function that your app calls.
- `std.sys.Host` isn't there. Provide the services that `Live` needs one by one, as [the example](../examples/ios/ios.blood) does.
- **Name whom to trust.** iOS has no folder of certificates that OpenSSL could read, so with the defaults every relay and lookup server with https is refused. Set `roots: .Some(iroh.MOZILLA_ROOTS)` or your own list in `iroh.Config`, or the relay's `ca_sha256`. `iroh.Config.n0` does it for you. A proxy that is itself spoken to over TLS always needs the system's roots, so it can't be used there.
- **Expect no port mapping.** It needs multicast, for which Apple's documentation asks for the entitlement `com.apple.developer.networking.multicast` and for `NSLocalNetworkUsageDescription`. We haven't tried it.

## Memory after many callers

An endpoint keeps the room that it once needed for connections open at the same time. At most `max_connections` can be open, so it stops growing there. With `give_tokens` it also remembers up to 65,536 used tokens, about 2 MB. The number of callers that came and went doesn't matter.

On macOS the resident size (RSS) stays near its peak, because the system leaves freed pages with the process. Look at the footprint instead, which `footprint` and `vmmap --summary` show.

## Where biroh differs from iroh

| | biroh | iroh |
|---|---|---|
| One key in two places | don't, except during a move | possible |
| A peer after the other side restarted | hears at once that its connection is gone | waits until it times out |
| Port mapping | off, finds the router by UPnP's search | on, asks the gateway directly |
| A change of network | the system tells it; where it refuses, noticed within about 5 seconds | the system tells it |
| IPv6 addresses offered | one | all |
| Which relay is ours | measured every 5 minutes, to spare the battery | every 20 to 26 seconds |
| A relay that only QUIC reaches | never taken | taken |
| A silent relay after a question | has 5 seconds | has three round trips, 0.5 to 5 seconds |
| Several sockets of one family | the system's routing table decides which one sends | the app can name a network for each |
| An address missing at the start | with `listen_if`, tried again at every change of network | left out for good |

[iroh's tests and ours](tests-of-iroh.md) go through the rest line by line.

## Other limits

- With a socket at `[::]` an endpoint offers one IPv6 address by itself, the one from which the system would send. iroh offers all. Name the others in `listen`.
- Linux has passed the tests in CI, on x86-64 and arm64. We haven't measured or used it beyond that.
