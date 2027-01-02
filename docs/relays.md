# Relays

A relay passes packets between endpoints that can't reach each other directly. It sees who talks to whom and how much, never what. iroh's relay and ours both work with iroh and with biroh.

## Running your own

`RelayServer.bind` in `iroh.live` starts a relay. Then either call `step` in a loop, or `run` once.

- **You decide who gets in,** with a layer for `iroh.live.Admission`. `Admission.Listed(ids, token)` lets in those ids and whoever brings the token, nobody else. An empty token counts as none. `Admission.Unlisted(ids)` lets in everybody but those.
- **A web page of yours can decide,** as with iroh's relay: provide `Admission.Hook` and call `run_hook` in a task of its own. The page gets an empty POST with the id in `X-Iroh-Endpoint-Id`. Only a 200 with exactly `true` lets the client in, a redirect doesn't. The page needs https unless it is on the same machine.
- **A layer of your own** gets the number of each connection beside the id, since an endpoint may have several. `undecided` lets a client wait at the door for ten seconds at most. Wake the relay with `RelayServer.waker()` when you know the answer. `came` and `left` tell you who is there, and `disconnect` ends one connection or all of an id. `disconnect` and `close` need `Admission` too, so call them inside the `provide` that holds your layer.
- **A token can also come as `?token=`** in the address. It counts only when there is no `Authorization` header. [An address is public](#certificates), so use the header where you can.
- **Without a certificate** it speaks http and listens on this machine only.
- **Its URLs, its certificate and its rate can change while it runs,** from any thread, by the handle that `RelayServer.settings()` gives. Whoever is logged in stays. When to read the files of a renewed certificate again is up to you, and one that can't be used changes nothing. A `DiscoveryServer` beside it still needs a restart for that.
- **It speaks version 3 of the relay protocol,** which iroh has from 1.6 on. `min_version` 2 or 1 lets in older clients as well. Such a login doesn't say which relay it is for, so another relay that the client logs in to can pass it on to yours. Set it only if you need those clients.
- **`rate`** holds back a client that says more than its share. Nothing is lost at the relay for that. Below about 1,000 bytes a second a client may lose its connection.
- **`RelayServer.meter()`** counts clients, packets, bytes and what was dropped, for any thread to read.
- **`captive`** is for a relay with a certificate. It answers `/generate_204` in plain http, and nothing else, so that clients notice a login page in between. Give it port 80 of the relay's host. A relay without a certificate answers that page itself.
- **One thread or several.** `step` serves in the thread that calls it. Under load, up to three more help with reading, ciphers and writing. `run(threads)` serves with that many threads beside the calling one, until its task is cancelled. The calling thread takes logins and requests, and each client then belongs to one of the others. It takes 64 threads at most, and more count as 64. Choose one way from the start: `run` fails if somebody has already logged in through `step`.
- **How many threads for `run`?** We measured 20 pairs of clients on a Mac with 18 cores. With one thread for each core our relay was ahead of iroh's in [every row](benchmarks.md#the-relay-under-load). They cost 1.5 to 3 times the CPU of `step` for the same traffic, and only one row was clearly faster for it: packets of 16,000 bytes over https, by 61 %. Packets of 1,200 bytes one or two threads pass on about as fast, for a third or half of the CPU, so for small packets two are enough. With large packets over https two were 18 % slower than iroh's relay in the median, slower in 9 of 12 runs, which is not a clear difference. One was 45 % slower, in all 12. The relay, the senders and the readers ran on the same Mac beside other work, so these numbers compare relays and don't tell what a server carries.
- **With `run`, several threads ask `Admission` at once.** A layer of your own has to be ready for that.
- **A key press beside a large transfer** waits behind what the relay holds for that client. With `run` that is up to eight times `RelayServerConfig.queue` while the client's thread is late, so 2 MiB unless you set `queue`. We tried smaller sizes by changing the eight and leaving `queue` alone:

  | May wait for a late client | Key beside a transfer, median | QUIC packets lost | Transfer beside it | Transfer alone |
  |---|--:|--:|--:|--:|
  | 256 KiB, as up to 0.3.1 | 0.87 ms | 0.75 % | 274 MB/s | 215 MB/s |
  | 512 KiB | 1.08 ms | 0.33 % | 357 MB/s | 384 MB/s |
  | 1 MiB | 1.58 ms | 0.07 % | 356 MB/s | 372 MB/s |
  | 2 MiB, as it is | 1.59 ms | 0 | 370 MB/s | 442 MB/s |

  Medians of 12 rounds over https with two threads, on 29 December 2026. The relay and both endpoints ran on one busy Mac, so the times vary a lot. The endpoints were 0.3.2 with one change on trial in every round: QUIC gives back the memory of a stream's buffer when it is empty. The loss is that of the runs with the key. Compare these rows only with each other: the [changes](changes.md) name 0.91 ms and 977 MB/s for the same 2 MiB, from other runs with other endpoints and another load, and we have not looked into what makes the difference. We kept 2 MiB because no packet was lost with it in any of the 12 rounds. A smaller `queue` should bring the key back sooner too, but it also leaves less room for a client whose own line is slow. We have not measured that.

| Limit | |
|---|--:|
| Time to log in | 10 seconds |
| Request head | 16 kB |
| Packet | 64 kB |
| Clients | 1,024 |
| Connections per id, one more ends the oldest | 4 |
| Waiting per client, with `run` up to eight times that while only its thread is late | 256 kB |
| Clients that haven't logged in | 256, at most 32 per host |

What goes over that is dropped, and QUIC sends it again. `RelayServerConfig.queue` sets the 256 kB. Once 64 times as much waits at one thread, each of its clients is back at 256 kB.

## Public addresses

Two endpoints behind different home routers (NAT) can meet directly only if somebody outside tells each its public address. Without that they stay on the relay. Three servers can do it:

- **iroh's relay,** at the port in `iroh.Relay.discovery_port`, 7842 unless changed.
- **Our `DiscoveryServer`,** which iroh asks too. Run it beside the `RelayServer`, in a task of its own, with the same certificate.
- **Our `Reflector`,** a small STUN server for biroh endpoints only. Name it in `reflectors` or `reflector_port`.

If you name several, an endpoint stays with the first that answered until that one falls silent, because behind some NATs each of them sees another port.

A `DiscoveryServer` has 4,096 places. When 256 callers haven't finished their handshake, each new one first has to show that it really is at its address, so a flood from made-up addresses can't take all places. That doesn't hold back callers at real addresses. While all places are taken, no new endpoint learns its public address. The relay goes on.

## Certificates

An `https://` relay or lookup server is checked in one of these ways, and nothing turns the check off:

- against the system's roots, the default
- against the roots in `iroh.Config.roots`. `iroh.MOZILLA_ROOTS` is the list iroh has built in. If one root can't be read, the whole list is refused
- against one CA, for a relay, by its SHA-256 in `iroh.Relay.ca_sha256`

On a Mac, "the system's roots" are OpenSSL's: `/etc/ssl`, or the file that `SSL_CERT_FILE` names. They are not the Keychain's. [On iOS there are none](connections.md#iphone).

An `http://` relay gets a token only if it is on this machine with no proxy in between.

**What stands after the `?` in a relay's URL is public.** Your address has the whole URL and carries it to everybody who may find you. A token belongs in `iroh.Relay.token`, which goes to that relay only.

## Old relays

biroh offers a relay version 3 of the relay protocol and no other. A relay that doesn't speak it answers with HTTP 426, and `Event.RelayFailed` says that this is why. A very old one answers with HTTP 400, which can mean other things too, so there you only hear the number. Set `is_old` in its `iroh.Relay` to offer it versions 2 and 1 as well. biroh never does that by itself: in those versions a login doesn't say which relay it is for, so the relay, or whoever answers in its place, could log in as you at another old relay.

iroh's relay speaks version 3 from 1.6 on, but only if its configuration names the URLs that clients know it by. It is better to add those than to set `is_old`.

## When your relay goes away

An endpoint dials it again, after pauses that grow to 30 seconds. They vary by a fifth, so that not all clients come back at once.

## Number zero's public servers

`iroh.Config.n0(alpns)` sets what iroh's own preset sets: the nearest of four public relays, a lookup server at `dns.iroh.link` and Mozilla's roots. The relays are also asked for our public address. An id is then all that `connect` needs:

```blood
let near = iroh.Endpoint.bind(key, iroh.Config.n0(["echo/1"]))?
let conn = iroh.Endpoint.connect(near, iroh.EndpointAddr { id }, "echo/1")?
```

**Those servers are not ours.** They belong to number zero (N0, INC.), who neither know nor endorse this project. Their [public relays](https://docs.iroh.computer/iroh-services/relays/public) are for development and hobby use, have rate limits, support the latest iroh only and come with no guarantee. They see your IP address, your id and whom you talk to or look up, never what you say. Anyone who knows your id can look up which relay you are on.

Meeting by id through them works. We have not yet got a public address from them: in December 2026, from the one network we tried, the relay in Europe answered neither iroh 1.7.0 nor us at UDP port 7842.

For anything that others rely on, run your own relay and lookup server, ours or iroh's:

```blood
iroh.Config {
    alpns: ["echo/1"]
    relays: [iroh.Relay { url: "https://relay-1.example", discovery_port: .Some(7842) }, iroh.Relay { url: "https://relay-2.example", discovery_port: .Some(7842) }]
    lookup: .Some(iroh.Lookup { url: "https://dns.example/pkarr", dns: .Some("dns.example") })
    listen: [std.sys.SocketAddr.unspecified(0)]
}
```

## Proxies

`iroh.Config.proxy` names one HTTP proxy, `http://login:password@host:port`, for every relay and lookup server, those of your peers too. We have tried it with our own test proxy only.

biroh reads no variables by itself. To use the proxy that the environment names, pass it on:

```blood
proxy: iroh.live.proxy_from_env() { name => std.sys.Env.var(name) }?
```

The first that is set of `HTTP_PROXY`, `http_proxy`, `HTTPS_PROXY` and `https_proxy` counts, whatever the relay's scheme. `NO_PROXY` isn't read. A value that is no proxy's URL is an error, which doesn't quote it.

A proxy named for one relay goes first. `iroh.Proxy.through(url, relay)` makes one from a URL, or write it out:

```blood
iroh.Relay {
    url: "https://relay.example"
    proxy: .Some(iroh.Proxy { host: "proxy.example", port: 3128, hello: "CONNECT relay.example:443 HTTP/1.1\r\nHost: relay.example:443\r\n\r\n" })
}
```

`hello` is the whole request the proxy gets first, with a login if it wants one. biroh waits for a 2xx answer and goes on inside the tunnel. Anything else comes back as `Event.RelayFailed`, as text and as data, also when the proxy is silent or out of reach. You can also say whether the proxy itself is spoken to over TLS.

No single relay can be exempted from `Config.proxy`. A relay token over http together with a proxy is refused.

Direct paths, QUIC to relays and name servers asked by HTTPS go past the proxy.
