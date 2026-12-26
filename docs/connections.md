# Connections

How biroh connects, what you can set, and where it stops. The settings are fields of `iroh.Config`, and the calls belong to `iroh.Endpoint`.

## Packages

| Package | Folder | What it is |
|---|---|---|
| `iroh` | `pkg/iroh` | Keys, ids and the `iroh.Endpoint` service. No C. `iroh.Endpoint.Test` connects endpoints in memory, for your tests |
| `iroh.live` | `pkg/iroh/live` | `iroh.live.Live`, the service over UDP and relays, and the servers `RelayServer`, `DiscoveryServer` and `Reflector` |
| `quic` | `vendor/quic` | Blood's `quic` with [our patch](../vendor/quic/README.md), ngtcp2 and OpenSSL. It replaces Blood's: a program can hold only one of the two |
| `iroh_speed` | `pkg/iroh/speed` | The tool behind the [benchmarks](benchmarks.md). Its relay lets in whoever sends the fixed token `speed`, so use it on 127.0.0.1 only |

## Keys and ids

An endpoint's id is its public key. biroh generates, parses and stores keys and signs with them. It reads and writes ids in the forms iroh prints: hex, base32 and z-base-32.

## Dialling

- `connect` tries the relay and up to 16 direct addresses at once. The first that reaches the right id becomes the connection, and the peer's app sees only that one.
- A wrong answer from one address doesn't stop the others, so a stranger at an old address can't end the dial. The price: a peer that doesn't speak your protocol is refused only after every other address has failed. That takes about ten seconds if one of them is silent.
- If the relay was first and a direct address works too, the connection moves there. This also works with iroh.
- `Event.Connected` says who the peer is.

## From the relay to a direct path

A connection made through the relay looks for a direct path and moves there. If that path dies, it moves back within about 6 seconds. Streams carry on, and `Event.Moved` tells you.

- Finding an address that nobody named works only between two biroh endpoints. iroh 1.7 does it in its own multipath extension, which ngtcp2 doesn't have. With iroh, such a connection stays on the relay.
- The messages for it are our own (`punch.blood`). They begin with `ff-offer` and `ff-probe`, and changing those bytes would cut off older versions.
- An endpoint that was dialled gives its addresses away only after you call `trust`.
- Call `network_changed` when the machine moves to another network. Without it, only the regular probes notice a dead path.
- Behind home routers (NAT), somebody outside has to tell each endpoint its public address. See [public addresses](relays.md#public-addresses).
- The connection stays on the relay between two symmetric NATs, between a symmetric and a port-restricted one, and where UDP is blocked.
- We have tried all of this on one machine only, never across real routers.

## Finding a peer by its id

With `lookup` set, an endpoint publishes where it is on a server that speaks [pkarr](https://pkarr.org), such as [iroh-dns-server](https://github.com/n0-computer/iroh/tree/main/iroh-dns-server). It signs the record with its key. `connect` then needs only an id. It asks that server, and also a name server if `dns` names a domain.

- A lookup says where to knock, never who is there. The peer still has to prove its id.
- iroh endpoints that use the same server are found, and find ours.
- The record holds the relay. With `direct` it also holds the IP addresses, the public one among them once it is known.
- It is published every five minutes, and at once when the relay or the public address changes, after `set_relay` and after `network_changed`.

Without `lookup` nothing is looked up. There is no search in the local network and none in the BitTorrent DHT.

## Relays

A plain `iroh.Config` has no relay.

- With several `relays`, an endpoint asks each for `/ping` and takes the fastest. It asks at the start, every five minutes, after `network_changed` and when its relay goes away. It changes only to one that needs at most two thirds of the time, as iroh does. Existing connections stay where they are.
- The peer may be on another relay. An endpoint that has a relay itself connects to the peer's too, for as long as a connection needs it and a minute more. It sends no token there and checks the certificate as usual, except for a pinned CA.
- That other relay is out of reach if your own goes through a proxy, or if it has no TLS and yours has.

[Relays](relays.md) covers certificates, proxies, the public relays and running your own.

## Post-quantum keys

Peers agree on X25519 with ML-KEM-768 if both have it, and otherwise on X25519 alone, as iroh does. The first also protects recorded traffic from a future quantum computer. `post_quantum` in `Event.Connected` says which one it was. `key_exchange: .PostQuantumOnly` refuses peers without it, whoever dials.

## Speed settings

- **`congestion`** decides how fast a connection sends. Our default is BBR (v3), iroh's is CUBIC. BBR hardly fills a line's queue, so short messages stay quick beside a large transfer. Our streams are 0.2 to 3 % slower than iroh's on such lines, mostly because of it as far as we know. It also has [weak spots](benchmarks.md#where-bbr-is-weak), among them that it takes too much from others on some lines. `.Cubic` is iroh's choice.
- **`max_stream_window`** is how much a stream may hold that its reader hasn't taken yet. A stream carries at most that much per round trip. The default is 1.25 MB, as in iroh: less than 100 Mbit/s at 100 ms. A larger value lets it grow while the reader keeps up. It costs memory: a stream that grew and is then left unread can hold that much at each end, and a peer may have 128 streams open.
- **`max_packet`** lowers the longest packet, in both directions. You rarely need it: biroh probes what the path carries, up to 8,940 bytes.

## Your own event loop

`next` waits and does the work. If your app waits for other sockets too, take the poller with `lend` and call `work` instead. `work` never looks up names, because a resolver can take many seconds. It hands you `Event.LookUp`, and the relay stays down until you pass the answer to `found`.

## Other limits

- Streams go both ways. There are no datagrams and no one-way streams.
- Our own IPv6 addresses are offered only if `listen` names each of them, or once the relay's host has told us the one that `[::]` has.
- Linux has passed the tests in CI, on x86-64 and arm64. We haven't measured or used it beyond that.
