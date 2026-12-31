# Changes

## 0.4.12

Take it if your app sends messages beside a stream, or long messages now and then on lines that lose packets. bquic is v0.3.14 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`. No app needs another change.

- **When a path stops carrying long packets, a stream no longer stands still because shorter messages beside it still arrive.** We had a path carry only 1,300 bytes from some moment on, and sent a message in a packet of 1,250 bytes every 20 ms beside the stream. With `.Cubic` the stream stood for 0.11 seconds in the median of 60 rounds instead of 0.47, and the longest was 0.13 instead of 1.42. With `.Bbr` it was 0.07 seconds instead of 0.59, and the longest 0.24 instead of 1.93. A stream alone takes as long as before to notice, 0.75 and 0.54 seconds.
- **Fewer connections go back to packets of 1,200 bytes by chance,** only because the line loses some. With 1,400 bytes every 50 ms, a key every 20 ms and 10 % loss, 2 of 40 did so within a minute instead of 24. Those sent short packets for 27 % of the time, now for 2 %. With a stream and `.Bbr` it was none of 44 at 2, 5 and 10 % loss, instead of 14, 39 and 44. With `.Cubic` it was 6 of 44 at 10 %, instead of 15. In a stream such a fall lasted less than a second, and we measured no more data a second without it.
- **If your app sends only long messages now and then, a path that really stops carrying them is noticed 40 ms later than before,** after 0.16 seconds instead of 0.12. That is the price of the second point.
- **Large transfers and keys beside them are as fast as with 0.4.11.** With `.Bbr` a transfer was 13 % behind in 24 rounds, and level in the 120 rounds after them. [bquic's changes](https://github.com/DwieDave/bquic/blob/v0.3.14/docs/changes.md) have the details. With `.Cubic` and 2 % loss iroh still carries more: we were 10 % behind it with 0.4.11, and did not measure it beside this version.

We measured on one Mac, over loopback with a line of 100 Mbit/s and 40 ms there and back between the programs, without a relay. It was biroh 0.4.9 and 0.4.11 on the new bquic, before this release, each beside itself on bquic v0.3.13. Of the 60 rounds in the first point, 40 were with 0.4.12 itself, beside 0.4.11.

## 0.4.11

bquic is v0.3.13 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`. No app needs another change.

- **When the direct path dies while your app keeps sending, the relay takes over after 0.2 to 0.4 seconds.** Until now every new packet put off the moment at which a dead path was noticed. We measured it with a router that gives a new port to the side that only receives. With a message every 5 ms the silence lasted 0.2 seconds instead of 1.5, and with one every 20 or 100 ms 0.2 and 0.4 seconds instead of 5. In our simulated network, where a path dies for good, it was 0.33 to 0.41 seconds instead of 2.3 to 15. On a line with 300 ms there and back it still takes some 2 seconds.
- **After such a new port the connection is also direct again at that moment.** 0.4.10 took 1.5 seconds with a message every 5 ms, and 5 seconds with one every 20 or 100 ms.
- **If the other side's router lets in only those it has sent something to,** the silence after a change of network lasts 0.5 seconds with a message every 5 or 20 ms, instead of 1.8 and 5.7. With one every 100 ms it was 0.7 seconds instead of 15.
- **Whoever sends needs this version.** A peer with 0.4.10 or older can still go on into the dead path for up to 15 seconds.
- **A transfer that starts right after connecting now finds the larger packets on a line that loses some.** With `.Cubic` and 2 % loss it stayed at 1,200 bytes a packet until now, and never tried more. Now it reached 1,452 bytes in every run, within half a second, and carried 23 % more data. **iroh still carries more there:** we are 10 % behind it, and were 26 % behind. With `.Bbr` 20 of 20 connections found the larger packets instead of 15, and the speed is level with bquic v0.3.12 and with iroh's BBR.
- **On a line that loses 30 %, small messages cost more packets than before:** 5 % more with a message every 20 ms, and 8 % more with one every 100 ms. 4 of 12 connections also went over the relay for a moment. At 2 and 10 % loss we measured no difference, nor at 30 % with a message every 5 ms.

The times with a router and the transfers were measured on real sockets on one Mac, before the release, with the changes that are now in bquic v0.3.13.

## 0.4.10

Change the tags of `iroh` and `iroh.live`. bquic stays at v0.3.12, and no app needs another change.

- **When a router gives your side a new port while it only listens, the connection is direct again after 1.5 seconds instead of 5.** The other side learns the new port only from a packet of yours. Now yours asks as soon as messages arrive over the relay. We measured this with a message every 5 ms. The silence before the relay takes over is still 1.5 seconds. iroh had messages again after 29 ms in half of our rounds, and after 0.4 to 4.3 seconds in the others. With a message every 20 ms or less often nothing changes: the silence lasts 5 seconds, as before.
- **A server that doesn't know its public address no longer loses callers that change networks.** This is about connections without a relay, when the new network lacks the address family in use. With 0.4.9 the connection ended if the server had named other addresses. Now the caller also tries the address it dialled, a second after the others.
- **The caller keeps an address that it dialled until it has a socket for it,** if there is none right after the change of network. And if it knows no address of its own, it tries those it dialled at once.
- **A correction:** the docs said that the relay takes over in well under a second when the direct path dies. For an app that keeps sending that is wrong, in this version too. See [From the relay to a direct path](connections.md#from-the-relay-to-a-direct-path).

## 0.4.9

Change the tags of `iroh` and `iroh.live`. bquic stays at v0.3.12, and no app needs another change.

- **If the relay falls silent at the moment when the side that dialled changes networks, the connection is direct again after about half a second at most.** Until now that took up to 15 seconds if the old path was a fast one, with 10 ms or less there and back. While the relay is silent, two cases still end it: the side that was called is behind a home router, or it is the one that moves, to a network without the address family in use.
- **Without a relay a connection goes on after such a move when the other side never called `trust`, too.** With 0.4.8 it ended if the new network lacked the address family in use. Now the side that dialled tries the addresses it dialled again, and those your app gave it with `add_address`. It tries seven at once, and if all of these lead nowhere the connection ends, so name the likeliest first. More is in [How often biroh looks](connections.md#how-often-biroh-looks).
- **After `add_address` an endpoint no longer keeps looking for a path when the peer has no room for one more.** We counted 12 rounds in the minute after it, and now 2.

## 0.4.8

bquic is v0.3.12 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`. No app needs another change.

- **After a change of network right after connecting, the direct path is back sooner.** Until now it could take some 5 seconds, since the peer that was called let the next try wait. That peer needs 0.4.8 for it.
- **Without a relay a connection now goes on when the side that dialled moves to a network without the address family in use, IPv4 or IPv6.** Until now it ended after `idle_ms`. The other side has to have an address of the other family that can be reached without help, and must have called `trust`. What happens in the other cases is in [How often biroh looks](connections.md#how-often-biroh-looks).
- **If the relay falls silent at the same moment, that move can take some 15 seconds.** Until now the connection ended.
- **On a busy Mac an endpoint with nothing to do wakes up far less.** macOS tells every endpoint of each address that somebody asks a way to and there is none, thousands of times a minute. Each of these woke the endpoint. Now they wake it about four times a second at most.
- **While the system talks that much, a change of network can take about 750 ms to be noticed,** not half a second. One that macOS drops without a word because it told too much at once is now found, too.
- **A stream's buffer takes no more than the stream may hold.** With the 1.25 MB that a stream has unless you set `max_stream_window`, it took up to 2 MiB until now, at each end. In our speed test whoever sends needs 28 % less memory at its peak: 4.9 MB and not 6.8. Whoever sends in bursts with pauses can need a little more: bquic measured 4.6 MB and not 4.4 with its own program.
- **A program no longer contains the path that bquic's `tls.c` had on the machine where it was built.**

## 0.4.7

Take it when you move to Blood 0.0.28. bquic is v0.3.10 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`. biroh itself does nothing differently.

- **biroh needs Blood 0.0.28** and is tested with that alone. Until now it was 0.0.23. Write 0.0.28 where your manifest names the toolchain. If you stay with Blood 0.0.23, stay with biroh 0.4.6.
- **Every `Grant` in your manifest needs a `source` now,** which says where the package it is for comes from, with the `path` if that is a Git repository. Blood 0.0.28 refuses one without it. The [README](../README.md#add-it) has all those that biroh needs. Write them first, then run `blood pkg update`.
- **With `.Bbr` whoever sends needs a little more memory at its peak:** about 80 kB, or 1.2 %, in our speed test. The rest of that test got better: 4 % more data a second, with 4 % fewer instructions. 0.4.8 takes much less than either.
- **An endpoint without a connection takes 0.19 MB more memory,** 4 %. With a connection it takes no more than before. 0.4.8 still takes 0.12 MB more than 0.4.6.

## 0.4.6

Change the tags of `iroh` and `iroh.live`. bquic stays at v0.3.8, and no app needs another change.

- **After a change of network the sockets are replaced before anything is sent.** Until now the first packets still left from the old ones, which were closed right after, so the answers to them were lost and had to be asked for again.
- **With `work` too, what waits at a socket is read before a change of network has it closed.** Until now a peer's goodbye could be lost there, and the connection stayed until it timed out.

## 0.4.5

Change the tags of `iroh` and `iroh.live`. bquic stays at v0.3.8. Your app needs another change only if it calls `work` and gives its sockets tokens that are the endpoint's.

- **`work` now fails if a socket of your app has a token that is the endpoint's,** as far as it can tell. The error is `Invalid` and names the token. Until now `work` kept what came for that socket to itself: your app never heard of it, and each wait returned at once, which could take a whole CPU.
- **The tokens your app may use are those larger than `iroh.WAKE` and smaller than `iroh.OURS`.** This was so before, but only the comment at `WAKE` said it. Look at your tokens before you change the tags, above all for one like the largest `u64`.
- **A socket of the endpoint that calls again and again and has nothing to read is made anew with `work` too,** not only with `next`. The same now holds for the sockets that are there for one address.

## 0.4.4

Change the tags of `iroh` and `iroh.live`. bquic stays at v0.3.8, and no app needs another change.

- **A peer whose key is one of the few that prove nothing is refused,** whether it calls or is called, as iroh refuses it. Until now somebody could come in under such an id without holding a key for it. No key made the usual way is one of them. If your app keeps a list of ids, `EndpointId.is_weak` finds them.

## 0.4.3

Change the tags of `iroh` and `iroh.live`. bquic stays at v0.3.8, and no app needs another change.

- **A new connection is there sooner,** directly and over a relay, and costs the end that is called less work:
  - What came together during a handshake is answered once, not packet by packet.
  - Whether a key is one at all is found out much faster. It is checked in the same places as before.
  - A handshake no longer waits a moment for more packets.
- **With `early` on, what an app says leaves with the endpoint's next round, as before, but no longer in the middle of reading an answer.** If the answer is there first, it goes as ordinary data. Nothing is lost.
- **`iroh` no longer needs Blood's package `uint`.**

## 0.4.2

bquic is v0.3.8 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`. No app needs another change.

- **The next connection to a peer is there sooner.** It goes on with a ticket from the last one, as with iroh, and nobody has to sign again. No data is sent early with it. Somebody who watches the line can tell that the two spoke before. `tickets: 0` in `iroh.Config` turns it off. More is in [Coming back to a peer](connections.md#coming-back-to-a-peer).
- **With `take_early` on, a ticket now ends two hours after both ends last signed.** Until now each connection with a ticket brought a new one for two hours more, so a stolen one could be used without end.
- **`bind` does less:** what all calls have in common is made at the first call. An endpoint that is only called never needs it.

## 0.4.1

Change the tags of `iroh` and `iroh.live`. bquic stays at v0.3.7, and no app needs another change.

- **An endpoint is logged in at a relay with TLS one round trip sooner,** as with iroh. It works both ways between biroh and iroh, and a relay that doesn't know it asks as before.
- **A connection begins with less work:** the endpoint prepares its key for calls once, at `bind`.
- **On Linux an endpoint notices at once that an interface was set down.** Without IPv6 it could miss that.
- **If the system lost the news that the IPv4 addresses changed, the endpoint finds out by itself.** It compares them once a minute, if it is awake anyway. A lost change of only the route or only IPv6 it still misses.

## 0.4.0

bquic is v0.3.7 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`. What bquic mended is in [its own list](https://github.com/DwieDave/bquic/blob/v0.3.7/docs/changes.md).

**Every app needs one more line in its manifest,** with port mapping or without: `Grant { via: ["iroh.live", "iroh.portmap"], caps: [.Clock, .Net, .Random] }`.

Most apps need no other change. Yours does if:

- **it matches `Event` without `_`.** There are six new cases: `StreamsAvailable`, `SameKey`, `Knocking`, `Early`, `EarlyOver` and `Seek`. The first two can come to anybody, the others only with a setting you turn on.
- **it uses `OUSTED`.** `SameKey { ours }` takes its place. Of two endpoints with one key the earlier one now stays logged in at the relay.
- **it runs a relay with an `Admission` of its own.** `admit` and `stays` get the connection's number too. `RelayServer.close` and `disconnect` need `Admission`, so call them inside the `provide` that holds the layer.
- **it calls `push_question` or `read_answer` by hand.** Both take the kind of question, and `read_answer` gives a `DnsAnswer`.

Two defaults are others now, which matters on a battery:

- `keep_alive_ms` is 5,000 and was 12,000. That is as often as iroh asks.
- `watch_network` is on: the system tells the endpoint when an address or a route changes, and until then it does nothing.

New for endpoints:

- **Your app can decide who gets a connection.** With `ask_first` every caller waits until you accept, refuse or ignore it, or make it prove its address first. A few hosts can't shut everybody else out: when all places are taken, the oldest knock of whoever holds the most makes room. [How it works](connections.md#who-may-come-in).
- **An endpoint notices by itself that the machine changed networks.** It can also ask the router for a port, listen at addresses that may be missing and offer addresses you name. [Addresses and networks](connections.md#addresses-and-networks).
- **One proxy for the whole endpoint,** and `proxy_from_env` for the one that the environment names. [Proxies](relays.md#proxies).
- **Your app can look up peers itself,** with `own_lookup`. `lookups` names more servers, and `lookup_counts` says how well each works. For a minute after a connection its peer's id alone is enough to dial it again.
- **`add_relay` and `remove_relay`** change the relays while the endpoint runs. If the peer's relay stays away, a connection goes on through another one that is known for it.
- **Data before the handshake is over (0-RTT)** with `take_early` and `connect_with`, and **records for qlog's viewers** with `qlog` and `read_qlog`. All are off by default.
- **`report`, `peer`, `counters` and `frames`** say what is known of the network, a peer and the traffic.

New for relays, all in [Relays](relays.md#running-your-own):

- URLs, certificate and rate can change while the relay runs.
- A web page of yours can decide who gets in, and a layer of your own hears who comes and leaves.
- `rate` limits what each client may send, and `meter` counts.
- iroh clients older than 1.6 get in if you set `min_version`.

Mended:

- **The connection to your relay is looked after when the network changes.** It is dialled again at once if your address on it is gone, and else has 5 seconds to answer. Since 0.1.0 such a connection was given up only after 45 seconds of silence unless the system reported an error. A peer you could reach only through the relay could be lost meanwhile.
- **When the end that was called moves to an address that the caller knew before,** the caller looks for a direct path at once. This was known in 0.3.7.
- **A machine with 32 addresses or more** now names its public address to peers. Before, such connections could stay on the relay. We found this in 0.3.6 and haven't looked at older versions.
- **biroh finds a direct path sooner if it opens only after some seconds.** A round that finds none is followed by one more after 5 seconds instead of 60. For a peer that can never be reached directly this costs a few more packets after each change.
- **Only a change of your own network gives a peer its early rounds again.** Before, whoever runs your relay could bring that about too.

Known: if the network changes and neither your app nor the machine notices, it can take 5 seconds until the connection is direct again. Meanwhile it goes over the relay, if there is one.

For whoever measures: `pkg/iroh/speed/moved.py` shows how long a connection takes to go direct again after a change of network.

## 0.3.7

Change the tags of `iroh` and `iroh.live`; your code can stay as it is, and bquic is still v0.3.4.

**Take this version for an app on a phone, or on anything else that moves from one network to another.**

- **After a change of network a direct connection could go on sending to a path that was gone, although your app had called `network_changed`.** The call looked for new addresses, but did not ask whether the paths in use still worked. A connection that had nothing of its own to say just then noticed it only some seconds later. Until then messages were lost, and what a stream carried came late. Now that call has every connection ask each of its paths at once, as iroh does, whichever end dialled.

Known: if the end that was called moves to an address which the other end knew before, and nothing gets through on the old path in either direction, it can still take about five seconds until the connection is direct again. Meanwhile it goes over the relay, if there is one.

## 0.3.6

Change the tags of `iroh` and `iroh.live`; your code can stay as it is, and bquic is still v0.3.4.

**Take this version now if you use a relay that lets in people you don't know, as iroh's public ones do, or if you run a relay yourself.** It mends three weaknesses that we found by holding biroh against iroh's own tests. We know of no case where somebody used them. None of them let anybody in or showed them anything of yours.

- **Anybody on the same relay who knew your endpoint's id could cut it off from that relay,** and do so again whenever it came back. **Every version since 0.1.0 was open to this.** Direct connections went on, but whoever could be reached only through the relay was gone meanwhile, and biroh waits longer before each new try. Now this does nothing, as with iroh.
- **Whoever you let in to a relay of yours could cut iroh's clients off from it,** since 0.1.0. Now a relay passes on messages of up to 65,536 bytes, which is iroh's limit, and whoever sends a longer one is let go.
- **The host of the relay that you chose could make your endpoint hold up to 16 MiB for each of its sockets,** over the connection by which it tells you your own address, since 0.2.0. Now it can say nothing else there.

## 0.3.5

bquic is v0.3.4 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`; your code can stay as it is.

- **On a Mac or an iPhone, your whole app could end when biroh sent on a socket that had been shut down.** It concerned the sockets that bquic opens for direct connections over IPv4, in every version since biroh has had them. Now only that send fails. We made it happen on a Mac by shutting the socket down ourselves, and don't know whether a system ever does so to a running app. Take this version for an app on a phone, where the system takes sockets away from apps that sleep.

What else bquic mended is in [its own list](https://github.com/DwieDave/bquic/blob/v0.3.4/docs/changes.md).

## 0.3.4

bquic is v0.3.3 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`; your code can stay as it is.

**Take this version if you let peers connect that you don't fully trust.** It mends a weakness that came from reading our own code. We know of no case where somebody used it.

- **A peer could set the pace at which biroh looks for a direct path to it,** and so how fast your side sends short packets to the addresses which that peer names: one that you dialled, and one that called you, if it came directly or your app trusts it. These could be addresses inside your own network, too. The packets carry nothing of yours, and the peer did not learn what came back. **Every version before 0.3.4 was open to this unless you changed something, since biroh has direct paths on by itself** (bquic alone has them off): with peers that keep to one path since 0.1.0, with several paths since 0.3.0. Now biroh looks up to five times in a row on a connection, while the peer's addresses come in, and from then on every five seconds at most, or after a minute if a peer names more than 64 addresses in between. A change of your own network still counts at once. bquic holds the pace of a peer that called you. If you take calls from strangers and can't update yet, set `max_paths`, which is there since 0.3.0, to 1: then biroh looks only for peers that your app trusts, and a connection has one path at a time.

Also mended:

- **Whoever tells you your own address,** the relay's host or a reflector, could make every connection look for paths again with each new answer, and the lookup server be told each time. Now a second change within five seconds waits for the next answer.
- **A relay that lets you in and hangs up right away** was dialled again every second. Now the pauses grow to 30 seconds, and start over once it has kept you for that long.
- **A relay of yours looked at all its clients after every request that `Admission.answer` got,** also a stranger's. Now it does so once a second, whoever asks. So somebody who may not stay is let go after a second or so, and no longer at once.
- **Whoever receives a lot over a relay needs less memory at the peak.** One turn takes less from the relay's connection before QUIC reads it, and no message is copied on the way. Nothing changes for whoever sends, nor over a direct path.
- For whoever measures: `take` and `keys` of `iroh-interop` take `--at URL` and then go only over the relay there, so that iroh's two ends and ours can be compared over the same one.

What else bquic mended is in [its own list](https://github.com/DwieDave/bquic/blob/v0.3.3/docs/changes.md).

## 0.3.3

bquic is v0.3.2 now. Change the tags of `iroh`, `iroh.live` and `bquic.native`; your code can stay as it is.

- **biroh builds and links for iOS,** from 17.4 on, for the iPhone and its simulator. CI builds and links an example for both, but does not run it there. [What is different on iOS](connections.md#iphone).
- **`.Bbr` no longer falls nearly silent** after some round trips in which almost everything was lost. In bquic's simulation what came next waited for up to 1.7 seconds, and now for 64 ms. We have not seen the fault on a real line. The default, `.Cubic`, never had it.
- For whoever measures: every round of `iroh_speed` takes `port=N` and `key=BYTE`, so that several can run side by side. `leave` shows whether a peer on a relay that was busy hears the goodbye.

What else bquic mended is in [its own list](https://github.com/DwieDave/bquic/blob/v0.3.2/docs/changes.md).

Known:

- **A peer can set the pace at which biroh looks for a direct path to it,** and so make your side send short packets to addresses of its choice. All versions before 0.3.4 have it, [which mends it and says more](#034).

## 0.3.2

bquic is v0.3.0 now.

**What had arrived before a connection ended can still be read,** whether the peer closed it or it was lost. Until now it was gone. After `Closed`, `read` gives what is left of a stream and `read_datagram` what is left of the messages, until you have read it all, call `stop` or `close_conn`, or have read nothing for a minute. What is kept is bounded, and the oldest goes first. The newest connection always keeps what it left. When you close a connection yourself, what you have not read is thrown away.

A stream that the peer had finished ends with `fin`, as always. One that it had not finished gives what arrived and then fails with `NotOpen`: it was cut, so don't take it for whole. One that it had reset fails with `Reset`.

This goes for what has reached your side. What was still on its way is lost as before, so let the side that receives last close the connection.

Also mended:

- **A goodbye that gets lost is said again** when no answer comes, as long as our binding is open. That also goes for one our own socket did not take.
- **On a Mac, over a direct path, a goodbye could be closed away unread** when the peer's program ended right after it. The connection then seemed open until `idle_ms` was over.
- **A relay on several threads threw away packets of a fast sender** when the receiving client's thread did not run for some milliseconds, although the client could have taken more. QUIC sends them again, which costs time. Now eight times `queue` may wait for such a client, 2 MiB unless you set it. Once 64 times `queue` waits at one thread, 16 MiB, each of its clients is back at `queue`. So is a client whose own socket is full.
- **When long packets stop arriving, biroh tries them again after a minute,** as iroh does. Before, it was ten.
- **On Linux one turn takes in 256 packets at most.** With 0.3.1 it could be up to 4,608, and a message had to wait behind them. We have a test for the limit and have not measured how much sooner a message comes.

What else bquic mended is in [its own list](https://github.com/DwieDave/bquic/blob/v0.3.0/docs/changes.md).

New:

- `close_within(at, ms)` closes an endpoint like `close`, but first waits until every peer has answered the goodbye or can't be reached any more, for `ms` at most and never longer than a minute. iroh waits up to 3,000. That it returns is no promise that the goodbye was heard: a peer that stays silent counts as out of reach after three timeouts, on a fast line a tenth of a second. It still hears the goodbye if it reads later and nothing got lost.
- `accept` in `iroh.wait` also gives you a peer that opened a stream, spoke and went before you looked. One that sent only messages and went is still not accepted.
- A relay on several threads sends a small packet that is alone from the thread that read it when the other one sleeps. Before, it woke the other one for it.

What a program may have to change:

- The tag of `bquic.native` has to be v0.3.0.
- **`RelayServerConfig.queue` allows more with `run` than before:** up to eight times that for one client, and about 64 times that for each thread. If you lowered it to save memory, lower it again. With `step` it means what it did.
- A layer of your own for `iroh.Endpoint` has to have `close_within`.
- `Endpoint.Test` now keeps what the other side did before it closed the connection. A test that expects `Closed` as the very next event may see `Opened` or `Readable` first.
- In `iroh.wait` a stream that was cut gives what arrived and then fails with `Closed` and the reason. One that was finished ends like any other, and one that was reset fails with `Reset`.
- Whoever runs our tests: without iroh's program the tests against iroh now fail. `blood test --skip-tag iroh` leaves them out, see [testing](testing.md).

0.3.2 and 0.3.1 or 0.3.0 can call each other. We tried that directly and over each other's relay, but not a move from the relay to a direct path.

Known:

- **With `.Bbr` a connection can send nothing for up to about two seconds** after nearly everything was lost for some round trips, and then goes on by itself. We know it from a simulation and have not seen it in a real run. The default, `.Cubic`, does not have this. 0.3.3 mends it.
- **A short message beside a large transfer waits longer than with 0.3.1's relay** when the relay runs on several threads: more of the transfer may now lie before it. In the median a key press came back after 0.91 ms instead of 0.49, and through iroh's relay after 1.26. 0.3.1's relay kept that wait short by throwing packets away. The transfer beside it now runs at 977 MB/s instead of 593. That was over https on a busy Mac, with nothing but the relay between the two, on 29 December 2026. On a calm Mac an earlier state of 0.3.2 was 1.3 % slower in such a transfer than 0.3.0. We have not measured the final one there.

## 0.3.1

bquic is v0.2.1 now. What that mends:

- **A new direct path that works one way only.** When everything then falls silent for a while, the connection keeps the path that had worked and goes on when the relay is back. In 0.3.0 it could end.
- **A program that was stopped for a few seconds,** such as an app in the background, goes on at once. In 0.3.0 a message that got lost then came back after 5 to 9 seconds.
- **After a long gap in the line** a connection goes on within about two seconds. In 0.3.0 that could take as long again as the gap.
- A peer that closes the connection gets an answer, so it is done after one round trip.
- A flood of packets from made-up addresses no longer takes all places of a `DiscoveryServer`.
- **`.Bbr` finds back to its rate.** Over 40 seconds its transfer is now 2 to 3 % faster than 0.2.2's on all three lines we measured, and messages take about as long. On the line of 100 ms 0.3.0 was 6 % slower than 0.2.2.

bquic's own tests and simulations show the first two. We have not made them happen in biroh.

What a program has to change: `DiscoveryServer.bind` needs `std.sys.Clock`. Whoever doesn't call it changes nothing but the versions, and the tag of `bquic.native` has to be v0.2.1.

0.3.0 and 0.3.1 can call each other. We tried that directly and over each other's relay. We have no test in which the two move from the relay to a direct path.

Known:

- On Linux a short message beside a large download may wait until up to four full receives are worked through, together up to 4,608 packets. We found this by reading the code and have not measured it.
- **A message alone comes back later than with 0.3.0** when there is no line between: after 0.091 ms instead of 0.088 in the median, and 99 % come back within 0.25 ms instead of 0.17. For iroh we measured 0.141 and 0.28 ms, in another run. During a transfer the message comes back 7.5 % sooner than with 0.3.0, and the transfer is 13 % faster. See the [benchmarks](benchmarks.md#without-a-line-between).
- What 0.3.0 says about a message alone through our https relay still holds.
- **What you have not read when the peer's goodbye comes is lost.** Data that had arrived but was not read yet can't be read any more: `read` and `read_datagram` fail with `NotOpen`, also when the sender had its `Event.Delivered`. Until 0.3.2, let the side that receives last close the connection. We tested this on 0.2.2, 0.3.0 and 0.3.1, on a Mac. By the code it is the same in every earlier version and on every system. iroh still gives such data out, but the documentation of its `Connection::close` warns that they may be lost, and gives the same advice.
- **A closed connection may seem open to the other side for a while,** until `idle_ms` is over, 30 seconds unless you set it. 0.3.0 has this too. It can happen in two ways:
  - On a Mac, over a direct path: when the peer closed the connection and its program ended at once, our side could close its socket for that peer without reading the goodbye that lay in it. By the code, the last data the peer sent just before can go with it. On Linux there is no such socket, which we also know from the code only. 0.3.2 mends this.
  - The goodbye gets lost on its way. It is sent once and not repeated. 0.3.2 says it again when no answer comes, but not when a program closes its whole endpoint with `close`. For that there will be `close_within`, which waits for the answer for a while.

## 0.3.0

**Short messages now wait longer behind a large transfer, unless you set BBR.** The default for `congestion` is `.Cubic`, as in iroh, and no longer `.Bbr`. On a line of 20 Mbit/s and 40 ms with a long queue, a message sent during a transfer of 40 seconds came back after 460 ms in the median, with v0.2.2 after 117. The slowest took 583 ms instead of 309. The transfer itself was 5 % faster. That was on a busy Mac with a simulated line, on 26 December 2026. This brings the old way back, and [this is what it trades](connections.md#speed-settings):

```blood
iroh.Config { alpns: ["example/1"], congestion: .Bbr }
```

With it, the median message comes back 6 % sooner on that line than with 0.2.2, and the transfer is as fast. **On a line of 100 ms the transfer with `.Bbr` is slower than with 0.2.2** when it takes long: by 6 % over 40 seconds, in 16 of 20 pairs of runs. Over 12 seconds there was no clear difference.

The values of the runs over 40 seconds in this section are in [`measured-pairs.json` of v0.3.0](https://github.com/DwieDave/biroh/blob/v0.3.0/pkg/iroh/speed/measured-pairs.json). The file here has those of 0.3.1.

The new default against 0.2.2's, on the other lines we measured:

- 100 ms: the transfer is 3 to 5 % faster, and messages take about as long.
- 20 Mbit/s with a short queue: the transfer is 4 % faster, and the median message takes 24 to 37 % longer. Over 12 seconds the slowest also takes 7.5 % longer, in 23 of 30 pairs, and over 40 seconds there was no clear difference.
- 20 Mbit/s with a very short queue, 20 packets: the transfer is 19 % slower, in 27 of 30 pairs. The median message comes back 3 % sooner and the slowest 36 % sooner.
- No line between, two programs on one Mac: the transfer is 5 % slower, in 10 of 10 rounds, and the median message comes back 14 % sooner.

It takes more memory than 0.2: on a line of 100 ms a receiver 7.1 MB at most, where 0.2 took 6.3, a sender 10.6 instead of 8.1, and a receiver that stops reading 11.0 instead of 7.7. Those were measured on different days, not side by side.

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
- On Linux on arm64 there is nothing to build first any more. The libraries come with bquic, as on the other systems.

What a program written for 0.2 has to change:

- The `Dep` and `Grant` lines, see the [README](../README.md#add-it).
- `quic.Native` is `bquic.native.Native`.
- `iroh.Event` has more cases: `OpenedOneWay`, `Delivered`, `Datagram` and `DatagramWritable`. A `match` without `_` has to name them.
- A layer of your own for `iroh.Endpoint` has to have the new calls.

Known:

- A message alone takes about 0.02 ms longer through our https relay than through iroh's, 0.194 ms against 0.175 in the median. During a transfer it takes half as long. See the [benchmarks](benchmarks.md#our-https-relay-and-irohs).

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
