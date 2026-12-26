# `quic`, patched

This is Blood's `pkg/quic` from v0.0.23, unchanged there since v0.0.22 (MIT, see `LICENSE`) with eight additions: RFC 7250 raw public keys, which iroh requires and upstream does not offer, moving a connection to another path, TLS 1.3 over a byte stream with a pinned CA, for https relays, which reads and writes the caller's buffers in place, a close that tells the peer why TLS refused its handshake, Retry packets, UDP in bursts, streams whose room grows, and QUIC address discovery, which ngtcp2 does not have: 137 lines of C that keep its frames away from ngtcp2 instead of changing it. `changes.patch` is the whole change to its source; `raw_key_tests.blood`, `migrate_tests.blood`, `pipe_tests.blood`, `retry_tests.blood`, `burst_tests.blood` and `discovery_tests.blood` test it, and `fuzz/pipe_fuzz.sh` runs the byte stream's and address discovery's C under sanitizers: run it after every change to them. `package.blood` also drops the two `batches`, which named the original folder, and links the libraries below instead of installed ones. Go back to `Dep { name: "quic", source: .Blood }` once Blood has the same API.

- `ClientTlsCtx.with_raw_key(config, peer)`: a client that completes a handshake only with the holder of the Ed25519 key `peer`.
- `ServerTlsCtx.with_raw_key(config)`: a server that takes any client proving an Ed25519 key.
- `Connection.peer_raw_key()`: the key the peer proved. `Connection.negotiated_group()`: the key exchange both agreed on.
- A list of CAs with one that cannot be read is refused, where Blood's takes those before it. And a `Server` takes a packet that cannot be sent for a lost one, where Blood's `drive_once` fails: a client names its own address, so it could stop the server for everybody.
- `Connection.migrate(local, remote, now)`: moves a client's connection to another path once the peer has answered on it. The server has to set `TransportConfig.allow_migration`.
- `TlsPipe`: one end of a TLS 1.3 connection without a socket, on the same contexts. A client sends nothing before the server's certificate and name are verified. A peer that asks for new keys more than four times in a megabyte is given up.
- `ClientTlsCtx.pin_ca(sha256)`: the last certificate the server sends has to have this SHA-256, and is then the only root.
- `Burst`: up to 64 packets that one call to the system sends or receives, and where each goes or comes from. `Connection.write_burst(burst, now)` fills one, at the connection's pace. `Connection.remote_addr()`: the path in use. `tune(fd)` makes a socket ready for it: packets go whole or not at all, and there is room for what is under way. With `max_udp_payload_size: JUMBO` a connection then looks for paths that carry more than Ethernet's 1,452 bytes, up to 8,940, such as this machine's loopback. When a path stops taking long packets, they are 1,200 bytes after about a second, and longer ones are tried again after ten minutes.
- `TransportConfig.address_discovery` ([draft-seemann-quic-address-discovery](https://datatracker.ietf.org/doc/draft-seemann-quic-address-discovery/), with the numbers noq 1.7 uses): `Connection.seen_at()` is where the server says it sees this client, `Connection.report(at)` says it to a client, and `Server` does that by itself. A client only asks and a server only tells. Nothing is taken or sent unless both said so in the handshake, and a connection without it runs none of this code but one comparison a packet.
- `write_retry(secret, packet, from, now, out)`: answers a first packet without keeping anything of it. `Connection.server_after_retry(secret, …)`: takes the client that came back from the address the Retry went to.
- `TransportConfig.max_stream_window`: how far a stream's room to receive may grow while it is read, by ngtcp2's own rule, and what it may hold to send with it.
- `peer_of(fd)`: who is at the other end of a TCP connection, IPv4 or IPv6. It has nothing to do with QUIC, but `std.sys.Net` does not say it, and here is C already.

## The C libraries

**macOS:** `native/macos` holds OpenSSL 3.5.10 with [`openssl.patch`](openssl.patch) and ngtcp2 1.27.0 with [`ngtcp2.patch`](ngtcp2.patch) as static libraries, with their headers, for macOS 15 and later on Apple silicon. `native.sh` built them on macOS 26.7.3 with the Command Line Tools 27.0, which is Apple clang 21.0.0 (clang-2100.3.34.2) and the macOS SDK 27.0: it downloads both at the versions and SHA-256 hashes written in it, applies the patches, which have to fit exactly, and its flags are in it too. It writes no date and no path into them, and with those tools it gives the bytes below again. **With any other compiler or SDK it gives others:** the SDK's version alone is in every object, and Xcode 26.6 has a clang that calls itself 21.0.0 as well but is another build. CI has that one, so it can only build twice and compare the two with each other; a run on `main` or `next` keeps them as an artifact. [`tools/check-macos.sh`](../../tools/check-macos.sh) builds them anew and compares them with those here, for whoever has these tools. Nobody but the author has done that so far. When the folder is already what the script describes it does nothing; remove `native/macos/built` to build again. It needs a C compiler, make, patch, perl and curl, takes about a minute, and installs nothing. A program that links the libraries needs only system libraries.

```
a80c3159e1388c56a844dad120701d49ebf4e53b5ea0336b502897f31591e79f  native/macos/lib/libcrypto.a
537e88d83015304fb0c8bb38a7b67618432f067c52b935007fbe34b9dd05e83b  native/macos/lib/libngtcp2_crypto_ossl.a
29ebea9e43af0b0ca9587eb35100a84a28bdcc0e34afce56d0efa2ba67dbaf09  native/macos/lib/libngtcp2.a
082bc844a67f6f08694efa70a4705910aef5891e690d3e762581e377dabb7478  native/macos/lib/libssl.a
885f1bb997408bd5e549534e1de079f083289a34f41050b7fd055248225bce95  native/linux/lib/libcrypto.a
9f8cc9e158569a9b001a96edefd0462afe97b051115956d7e2d170cda265b55f  native/linux/lib/libngtcp2_crypto_ossl.a
3319f07f1220eca0584525654bc0a79bcc882c0710e96203923e4dd63868bfc0  native/linux/lib/libngtcp2.a
a7b8ae5c32254678708f19c29e1e26ea297770c607da57a596f7b074e6e5a751  native/linux/lib/libssl.a
```

**`openssl.patch`** adds one name to `crypto/armcap.c`, "Apple M5", as OpenSSL's own commit [`9b810d9256`](https://github.com/openssl/openssl/commit/9b810d9256b3adbf558517f4fd7ee2d2c5464746) did for 4.0 and later. On macOS, OpenSSL takes its fastest code for AES-GCM and SHA-3 only on processors it knows by name, and 3.5 knows M1 to M4. On an M5 Pro, sealing 1,200 bytes with AES-128 takes 140 ns with it instead of 171, and 8,900 bytes 770 instead of 1,026. In our relay over https that is 4 % less CPU for packets of 16,000 bytes, and in a direct stream a few percent at most. Other processors and Linux get the same code as before: the line is for macOS only. No test fails without it, since only the time changes. A later chip needs its own name again.

**`ngtcp2.patch`** changes ngtcp2 in three places. The numbers are from a line of 100 ms there and back on one Mac, two runs each or more, iroh 1.7.0 beside it:

- `ngtcp2_bbr.c` and its header: BBR computes its speed anew, from the round trip it has measured, when the window was full for the first time. ngtcp2 begins with a guess of 1 ms, and until BBR's start is over the speed can only rise. So on a long line a stream filled the whole window at once, again and again, and a key pressed just after waited a round trip more: the slowest of about 113 took 195 ms, 138 with this change, and about 103 since `write_burst` also sends less at once there, with iroh 112 to 129. Not before the window was full, because a true speed that early starts a timer after every single key. The window grows a little slower in the first second for it.
- `ngtcp2_conn.c`: the peer hears of new room for a stream after an eighth of its window was read, as with iroh, not after a quarter. A stream that is held by its window carries 11.2 MB/s for it instead of 9.6, as much as iroh's.
- `ngtcp2_conn.c` and `ngtcp2.h`: a sender under BBR that lacks only the peer's window no longer counts as one with nothing to send, as long as more than half of its congestion window is on the way. Before, BBR never lowered what it took for the line's speed there, and of two such connections on a deep queue the second got 13 % of the line; now it gets 44. `quic_shim.c` tells ngtcp2 of it with a flag, since ngtcp2 does not know what a stream still has to send. More than half on the way means that a queue has built up, since BBR's window is twice what the line holds. That leaves out a stream that nobody reads any more: BBR would take the few keys beside it for the line's speed.

`window_tests.blood` of `iroh.live` fails without the first or the second, `beside_tests.blood` of `iroh_speed` without the third.

**Linux:** `native/linux` holds the same for x86-64. This repository's [CI](../../.github/workflows/ci.yml) built it on GitHub's machines in a container of Ubuntu 22.04 (glibc 2.35), with gcc 11.4.0-1ubuntu1~22.04.5 and binutils 2.38-4ubuntu2.14. The files come from two runs on `main` that gave the same bytes: [51832719707](https://github.com/DwieDave/blood-iroh/actions/runs/51832719707) at commit `81f6816` and [51839080318](https://github.com/DwieDave/blood-iroh/actions/runs/51839080318) at commit `2ecaa17`. Since then `native.sh` has come to name the processor in `built`, the note by which it knows its own work, and to apply `openssl.patch`, whose file is not in a library for x86-64. Neither changes a library, so only `built` was written anew, by hand. CI cannot write here. It builds the folder twice in every run, tests with what it built, and fails when the two differ by a byte from each other or from this one. The compiler comes from Ubuntu's archive and is not pinned, so that will also happen when Ubuntu changes it. On a system with an older glibc nobody has tried them.

**New libraries for Linux**, when `native.sh`, a patch or the compiler has changed, take two runs of CI on `next`, where it is started by hand, or on `main`:

1. The first fails for `linux-x86_64`, and only in its last step, "Compare the C libraries with those in the repository". If anything else fails, mend that first.
2. Take the artifact `native-linux-x86_64` of that run, whose `commit.txt` has to name the run and its commit. Check the files with its `SHA256SUMS`, and that against the sums in the run's log. Put `native/linux` in the place of the one here, write the new sums into the list above, and name the run in the paragraph before this one.
3. The second run, with these committed, has to pass.

**Linux arm64** has no libraries here: one folder serves one processor. CI builds them and passes all tests with them. Blood puts a fetched package back to what its tag holds, so building inside the fetched copy does not last. Fork this repository, run `vendor/quic/native.sh` there on Linux arm64, which puts them in the place of those for x86-64, commit `native/linux`, and name your fork in `package.blood`; or keep a clone inside your own workspace.

A program that ships these contains OpenSSL (Apache-2.0), ngtcp2 (MIT) and what ngtcp2 took from nghttp2 and PCG (MIT), so it has to carry their notices: the `LICENSE.*` files here.

The rest of this file is Blood's and describes the package without the patch: the limits it names, such as no Retry and no client migration, and its count of C symbols are those of the unpatched package, and its installation notes do not apply here.

# quic

Interoperable QUIC v1 transport (RFC 9000, RFC 9001, RFC 9002, RFC 9221, RFC 9287) for Blood (`namespace quic`), backed by [`libngtcp2`](https://github.com/ngtcp2/ngtcp2), `libngtcp2_crypto_ossl`, and OpenSSL via a narrow C11 shim (`quic_shim.c`) and explicit `quic.Native` FFI bindings.

Zero bespoke cryptography and zero `std.Unsafe` in Blood code: TLS 1.3 handshake, X.509 certificate chain and hostname/IP verification, CSPRNG (`RAND_bytes`), AEAD packet protection, header protection, and 1-RTT key updates are all delegated to OpenSSL and `libngtcp2_crypto_ossl`.

## Layered architecture

1. **Pure RFC 9000 wire primitives (`varint.blood`, `packet.blood`, `types.blood`, no capabilities):**
   - `encode_varint` / `decode_varint` / `varint_len` (RFC 9000 §16, shared directly with HTTP/3 RFC 9114 framing and QPACK).
   - `parse_packet_header` (RFC 9000 §17 long/short header parser with RFC 9287 `fixed_bit` preservation for DCID routing and Version Negotiation).
   - `StreamId` (62-bit validated ID with RFC 9000 §2.1 initiator/direction helpers), `ConnectionId` (0..=20 bytes), `TransportConfig`, `ClientConfig`, `ServerConfig`, `Error`, `Event`, and RFC 9000 §20.1 transport error constants.
2. **Capability-free sans-I/O engine (`conn.blood`, `needs { quic.Native }` only):**
   - Linear `ClientTlsCtx`, `ServerTlsCtx`, and `Connection` handles with zero sockets or clocks.
   - `read_packet`, `write_packet`, `write_packets_batch`, `next_expiry_ns`, `handle_expiry`, `close`, `initiate_key_update`, `write_version_negotiation`.
   - Full stream API: `open_bidi_stream`, `open_uni_stream`, `stream_write`, `stream_finish`, `stream_read`, `stream_reset` (`RESET_STREAM`), `stream_stop_sending` (`STOP_SENDING`), `stream_state`, automatic `MAX_STREAMS` replenishment on remote stream close, and coalesced FIFO `next_event`.
   - Unreliable datagrams (RFC 9221): `send_datagram`, `recv_datagram`, `max_datagram_size`.
3. **Live UDP endpoints (`endpoint.blood`, `needs { quic.Native, std.sys.Net, std.sys.Clock, std.sys.Poll }`):**
   - Linear `Client` (`Client.connect`, `stream_write_all`, `stream_read_to_end`, `drive_once`, `flush`, `close`) and multi-connection `Server` (`Server.bind`, DCID demultiplexing across IPv4/IPv6, automatic `< 1200B` Initial filtering, automatic Version Negotiation, `drive_once`, `flush_all`, `close`).
   - Uses batched UDP syscalls (`sendmsg_x` / `recvmsg_x` on macOS, `sendmmsg` / `recvmmsg` on Linux) when backed by `std.sys.Net.Live` with standard MTU (`<= 2048B`), falling back transparently to `std.sys.Net.send_to` / `recv_from` on non-native layers or jumbo payloads.

## Building HTTP/3 on top

[`pkg/http/h3`](../http/h3/README.md) is an HTTP/3 client and server built on this package. To write your own, build on either the sans-I/O `Connection` (for deterministic tests and custom reactors) or the live `Client` / `Server`:

- **Manifest & capabilities:**
  ```blood
  Package {
      name: "h3"
      caps: [.Net, .Clock, .Fs]
      deps: [Dep { name: "quic", allow_ffi: true, caps: [.Net, .Clock, .Fs] }]
  }
  ```
  Program roots wire `provide { quic.Native, std.sys.Net.Live, std.sys.Clock.Live, std.sys.Poll.Live }`.
  The `.Fs` grant is required by `pkg/tls`, which supplies the service-free reference-name parser.
- **ALPN:** Configure `alpn: ["h3"]` on `ClientConfig` and `ServerConfig`; inspect `negotiated_alpn()` after handshake completion.
- **Stream mapping (RFC 9114 §6):**
  - Open unidirectional control + QPACK encoder/decoder streams via `open_uni_stream()` (`2, 6, 10, ...` on client; `3, 7, 11, ...` on server) and classify peer streams via `stream_id.is_unidirectional()` / `stream_id.is_bidirectional()`.
  - Open client request/response streams via `open_bidi_stream()` (`0, 4, 8, ...`).
  - Cancel/abort streams with HTTP/3 application error codes via `stream_reset(id, code)` and `stream_stop_sending(id, code)`; close connections with `close(app_code, reason)`.
  - Reuse `quic.encode_varint`, `quic.decode_varint`, and `quic.varint_len` for HTTP/3 frame headers and QPACK integer prefixes.
  - Enable `TransportConfig { enable_datagrams: true, .. }` for HTTP/3 datagrams (RFC 9297 / WebTransport).

## Native dependency setup

`pkg/quic/package.blood` compiles `quic_shim.c` (`-std=c11 -Wall -Wextra -O2`) and links:

- `libngtcp2` (`>= 1.16`, tested on `1.25.0`)
- `libngtcp2_crypto_ossl`
- OpenSSL `libssl` + `libcrypto` (`>= 3.5` with `SSL_set_quic_tls_cbs`, tested on OpenSSL `4.1.0`)

On Apple Silicon macOS with Homebrew (`brew install libngtcp2 openssl`), headers and libraries under `/opt/homebrew/include` and `/opt/homebrew/lib` are searched automatically. On Linux, install `libngtcp2` (with OpenSSL crypto backend) and OpenSSL 3.5+ into `/usr/include` + `/usr/lib` or `/usr/local/include` + `/usr/local/lib`.

```sh
# Check, lint, and run focused debug & release tests (isolated store DB):
BLOOD_JOBS=2 blood --db /tmp/blood-quic-db check pkg/quic/
BLOOD_JOBS=2 blood --db /tmp/blood-quic-db lint pkg/quic/
BLOOD_JOBS=2 blood --db /tmp/blood-quic-db test pkg/quic/
BLOOD_JOBS=2 blood --db /tmp/blood-quic-db test --release pkg/quic/
```

## Trust boundaries & limitations

- **Trusted native FFI (`allow_ffi: true`):** `quic_shim.c`, `libngtcp2`, `libngtcp2_crypto_ossl`, and OpenSSL run as native C code with host process privileges; Blood does not sandbox foreign C libraries. `package.blood` explicitly enumerates all 36 `blood_quic_*` symbols (no wildcards), all `Native` extern ops are `priv`, and Blood code uses zero `std.Unsafe`.
- **Safe defaults:** `ClientConfig.verify` defaults to `VerifyMode.VerifyPeer` and refuses empty `server_name`. `VerifyMode.InsecureSkipVerify` is an explicit opt-in for local test harnesses only. `ServerConfig.max_connections` defaults to `1024` (must be `>= 1`), `Server` advertises `disable_active_migration`, and unread server events drop oldest once `65_536` are queued.
- **Current scope & limitations:**
  - Targets QUIC v1 (`0x00000001`) over macOS and Linux (Windows `Link` block and Wasm are not supported).
  - Does not yet expose 0-RTT session resumption / early data, client certificates (mTLS), server Retry token issuance, or active client connection migration.
  - `Server` is single-socket, single-threaded event-driven (`drive_once`); callers needing multi-core accept scaling should run multiple `Server` instances or shard connections above `Connection`.
- **Memory safety in `quic_shim.c`:** TX stream queues use fixed-address 64 KiB chunks recycled via a per-connection freelist so pointers held by `ngtcp2` until `acked_stream_data_offset` never move or dangle; completed streams are unlinked and freed once closed and drained.

## Interoperability

- **Interoperability:** Verified bidirectionally over live loopback UDP with real X.509 ECDSA P-256 CA + hostname verification (`ALPN: h3`, concurrent bidi streams, uni control stream, 1 MiB bulk stream, RFC 9221 datagrams, graceful `CONNECTION_CLOSE`) against **Quinn 0.11.12** (`rustls 0.23.48` + `ring 0.17.14` + `tokio 1.54.1`) in both directions (`Blood Client -> Quinn Server` and `Quinn Client -> Blood Server`).
