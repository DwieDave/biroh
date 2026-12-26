# Benchmarks

biroh beside iroh 1.7.0, each with its defaults.

**Every number on this page is from biroh 0.2, whose QUIC was ngtcp2.** 0.3 has [bquic](https://github.com/DwieDave/bquic) instead, with a BBR and a CUBIC of its own. BBR was the default then, so "ours" without a further word is BBR. Since 0.3 the default is CUBIC.

- **Where:** one Mac talking to itself, an Apple M5 Pro (18 cores) with macOS 26.7.3 and Blood 0.0.23, other work stopped. The "lines" are a small program, [`line.c`](../pkg/iroh/speed/line.c), that holds packets back. None of this is a real network.
- **When:** 25 December 2026, at commit `09278f8`, shortly before v0.2.0. No later commit up to v0.2.1 changes what these rows measure. v0.2.2 changed ngtcp2. BBR was no slower with that change on any of the three lines, in five runs or more on each.
- **How:** a cell is the median of six rounds, with the lowest and the highest. Every value comes from newly started processes, ours and iroh's take turns, and each round another one begins. What lies within 10 % reads as "level".
- **iroh:** `pkg/iroh/interop` for the endpoints and `iroh-relay` 1.7.0 without its metrics for the relay, both built with fat LTO and one codegen unit.
- **Libraries:** ngtcp2 1.27.0 with [`ngtcp2.patch`](https://github.com/DwieDave/biroh/blob/v0.2.2/vendor/quic/ngtcp2.patch), OpenSSL 3.5.10 with [`openssl.patch`](https://github.com/DwieDave/biroh/blob/v0.2.2/vendor/quic/openssl.patch).

"A key" is a short message and its echo, like a key press in a remote terminal. "p50" is the median of all keys in a run, "p99" the time that 99 % of them stay within.

Every single value is in [`measured.json`](../pkg/iroh/speed/measured.json).

## Direct, on loopback

On loopback our packets grow to 8,940 bytes, and iroh's stop at 1,452. Ethernet and Wi-Fi give both about 1,452, so ours are held to that in the rows beside iroh's. The rows marked "loopback only, larger packets" are ours without that limit. They say nothing about a real network.

The lead here doesn't come from BBR: ours is as quick with CUBIC, iroh's default.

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

## A line of 100 ms there and back

The line loses no packets. A run in which macOS dropped one was done again. A stream carries at most its window per round trip: 12.5 MB/s with the 1.25 MB that ours and iroh start with, 100 MB/s with 10 MB.

A window of 10 MB makes the stream eight times as fast. The sender then needs 21 MB of memory instead of 8, and a reader that stops 17 instead of 7.7.

The row over 40 seconds gives its 1.07 although that is within 10 %, because iroh was ahead in 12 of those 15 runs. More on it [below](#late-keys-on-a-long-line).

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

## A line of 20 Mbit/s and 40 ms, with a deep queue

1.25 MB can wait before this line. That is as much as a stream's window, so the queue never overflows and nothing tells CUBIC to slow down. This case suits BBR best. The lead comes from BBR and nothing else: with CUBIC a key waits 459 ms in ours and 470 in iroh.

| | better | ours | ours with CUBIC | iroh 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|--:|
| a key alone, p50, ms | lower | 40 (40 to 40) | 40 (40 to 40) | 40 (40 to 40) | level |
| a key beside a stream, p50, ms | lower | 47 (46 to 47) | 459 (327 to 459) | 470 (469 to 473) | 0.10 |
| a key beside a stream, the slowest, ms | lower | 93 (90 to 95) | 475 (469 to 480) | 495 (493 to 495) | 0.19 |
| how many keys that were |  | 220 (218 to 226) | 32 (32 to 39) | 31 (31 to 31) | – |
| the stream beside it after its first 2 s, MB/s | higher | 2.38 (2.38 to 2.38) | 2.42 (2.42 to 2.42) | 2.44 (2.44 to 2.44) | level |
| packets the full queue dropped | lower | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | – |
| packets macOS dropped | lower | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | – |

## The same line with a short queue

250 kB can wait, which is 100 ms. What doesn't fit is dropped, and CUBIC goes by that. If you set CUBIC here, the slowest key takes longer than iroh's: 159 ms (140 to 205) against 141.

| | better | ours | ours with CUBIC | iroh 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|--:|
| a key alone, p50, ms | lower | 40 (40 to 40) | 40 (40 to 40) | 40 (40 to 40) | level |
| a key beside a stream, p50, ms | lower | 47 (43 to 47) | 117 (117 to 128) | 120 (120 to 121) | 0.39 |
| a key beside a stream, the slowest, ms | lower | 90 (86 to 93) | 159 (140 to 205) | 141 (141 to 141) | 0.64 |
| how many keys that were |  | 221 (220 to 233) | 99 (96 to 100) | 100 (100 to 100) | – |
| the stream beside it after its first 2 s, MB/s | higher | 2.38 (2.38 to 2.41) | 2.42 (2.42 to 2.42) | 2.44 (2.44 to 2.44) | level |
| packets the full queue dropped | lower | 0.00 (0.00 to 0.00) | 246 (78 to 254) | 355 (354 to 355) | 0.00 |
| packets macOS dropped | lower | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | 0.00 (0.00 to 0.00) | – |

## Through an https relay

Both ends are ours, and only the relay changes. Packets between the ends have up to 8,940 bytes here: they travel inside TCP, so Ethernet doesn't cut them. A key beside a stream is quicker with our relay in every round. The other three rows are level.

| | better | our relay | iroh-relay 1.7.0 | ours ÷ iroh's |
|---|---|--:|--:|--:|
| a key alone, p50, us | lower | 170 (134 to 184) | 182 (154 to 195) | level |
| a key alone, p99, us | lower | 301 (222 to 353) | 316 (268 to 364) | level |
| a key beside a stream, p50, us | lower | 330 (319 to 356) | 393 (388 to 401) | 0.84 |
| a key beside a stream, p99, us | lower | 464 (442 to 498) | 654 (588 to 710) | 0.71 |
| the stream beside it, MB/s | higher | 1,972 (1,943 to 1,988) | 1,958 (1,921 to 1,988) | level |

## The relay under load

The clients are iroh's own.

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

## A stream by itself

Ours only, so a number and not a comparison. The first row is held to packets of 1,452 bytes, as on Ethernet and Wi-Fi.

| | better | ours |
|---|---|--:|
| 100 MiB direct, MB/s | higher | 1,108 (1,106 to 1,116) |
| 100 MiB direct, MB/s, loopback only, larger packets | higher | 3,087 (2,996 to 3,151) |
| 100 MiB over an http relay, MB/s | higher | 2,704 (2,620 to 2,860) |
| 100 MiB over an https relay, MB/s | higher | 1,941 (1,880 to 1,976) |

## Where BBR is weak

BBR was the default up to and with 0.2. Since 0.3 it is a setting, `iroh.Config.congestion: .Bbr`.

- **Our streams are slower on every line,** by 0.2 to 3 % in every single run, though the tables call it level: 11.18 against 11.26 MB/s at 100 ms, 11.13 against 11.31 over 40 seconds, and 2.38 against 2.44 twice at 20 Mbit/s. As far as we know most of that is BBR, which sends a little below the speed it has measured. With `.Cubic` ours were level at 100 ms, 11.29 against 11.27, and about 1 % behind at 20 Mbit/s.
- **It is slow for about 10 seconds** when the shortest round trip grows without the address changing, as when a VPN comes up.
- **It takes too much from others** where a line's queue is short, see [sharing a line](#sharing-a-line).
- **A key is late now and then** on a long line, see the next part.

`iroh.Config.congestion: .Cubic` has none of the last three, and less of the first. In exchange, keys wait behind a stream.

The values with `.Cubic` at 100 ms are from six runs in turns with iroh, with the code of v0.2.1. They are in [`measured-cubic.json`](../pkg/iroh/speed/measured-cubic.json).

### Late keys on a long line

On the 100 ms line our slowest key is mostly 10 ms quicker than iroh's in the first ten seconds. After that iroh's is the better one.

| The slowest key beside a stream, 100 ms line | ours | iroh 1.7.0 |
|---|--:|--:|
| 12 seconds, median of the table's six runs | 103 ms | 113 ms |
| 12 seconds, runs with a key above 120 ms | 7 of 46 | 1 of 46 |
| 40 seconds, median of 15 runs | 122 ms (112 to 166) | 114 ms (112 to 118) |
| 40 seconds, runs with a key above 120 ms | 9 of 15 | none |
| 40 seconds, v0.2.2's ngtcp2, median of 6 runs | 140 ms (106 to 174) | 113 ms (112 to 118) |
| the same with `.Cubic` | 112 ms (112 to 114) | |

The likely cause is BBR. Ten seconds after it last saw a new shortest round trip, it lets the line run half empty to measure anew. A key pressed just then waits, up to 70 ms in our simulation. A new shortest round trip, even by a few microseconds, starts the ten seconds again, so the first late key can come at any time after them.

What we saw fits that. In the runs over 12 seconds all but one late key came 10.6 to 11.9 seconds after the stream began. In those over 40 seconds the first came then in 6 of 15, and after 13 to 28 seconds in the other nine. iroh's came only in the first 0.7 seconds. We haven't traced the runs themselves.

The last but one test in [`window_tests.blood`](../pkg/iroh/live/window_tests.blood) shows when BBR measures. The 70 ms are from six runs of the same simulation over 40 seconds, which no file here holds. The time of every key above 105 ms is in [`measured-40s.json`](../pkg/iroh/speed/measured-40s.json) for the 15 long runs and for 14 of the short ones. They were made in the night to 26 December, at `09278f8` and changed only to run longer and to write down late keys.

## Sharing a line

How much of a line does a connection get that joins another one? This is a simulation: real connections of this repository's `quic`, with ngtcp2's BBR and CUBIC, in made-up time and without sockets.

The line carries 100 Mbit/s, 20 ms each way. Its queue drops what doesn't fit: 0.25 MB are 20 ms of waiting, 2.5 MB are 200. The second connection joins after 0.5 to 10.5, 30 to 40 or 180 to 185 seconds, at another moment in each of 250 starts. We count its share in its first 15 seconds, and from then on (but not before second 20) for at least 34 seconds. A cell is the median, with the least and the most, in % of the line.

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

- **With a short queue BBR is not fair to CUBIC.** It takes four fifths, whether it came first or second. It has up to twice the line's content on the way, which such a queue can't hold. It gives way only when more than 2 % are lost, CUBIC at every loss.
- **With a deep queue and our default window, 1.25 MB,** BBR and CUBIC get about half each, because the windows decide. Of two BBR connections the second gets 44 %. Up to v0.2.1 it was 13, see the third change in [`ngtcp2.patch`](https://github.com/DwieDave/biroh/blob/v0.2.2/vendor/quic/README.md#the-c-libraries).
- **From 15 seconds on nobody got less than 10 %** in any of these 4,000 starts. Before that, a CUBIC that joins a CUBIC can have as little as 2 %.

This is one rate and one delay, with only two connections on every line. Every value is in [`beside.json`](../pkg/iroh/speed/beside.json). `pkg/iroh/speed/beside.py` does it again, in 14 minutes on 12 cores.

### The same over sockets

Two connections over real sockets and the program that delays, with the same rate, delay and queues and the default window. The share of the second from 15 seconds on, in %.

**Measured with biroh 0.2, whose QUIC was ngtcp2.** Not measured again with bquic. Up to v0.2.1 ngtcp2 lacked a [change of ours](https://github.com/DwieDave/biroh/blob/v0.2.2/vendor/quic/README.md#the-c-libraries) that v0.2.2 has.

| biroh | queue | the first | who joins | share | starts |
|---|--:|---|---|--:|--:|
| v0.2.1 | 0.25 MB | our BBR | CUBIC | 18 (16 to 22) | 26 |
| v0.2.2 | 0.25 MB | our BBR | CUBIC | 19 (15 to 22) | 12 |
| v0.2.1 | 0.25 MB | our BBR | iroh | 20 (15 to 26) | 14 |
| v0.2.1 | 0.25 MB | CUBIC | BBR | 80 (79 to 83) | 14 |
| v0.2.1 | 0.25 MB | CUBIC | CUBIC | 45 (31 to 70) | 14 |
| v0.2.1 | 2.5 MB | our BBR | iroh | 50 (50 to 50) | 18 |
| v0.2.1 | 2.5 MB | BBR | BBR | 11 to 19 in 46 starts, 42 and 50 in two | 48 |
| v0.2.2 | 2.5 MB | BBR | BBR | 34 to 49 | 24 |

Every start is in [`beside-line.json`](../pkg/iroh/speed/beside-line.json).

## Measuring it yourself

You need 35 minutes in which nothing else runs:

```sh
blood build iroh_speed.main -o target/iroh_speed
cc -O2 -o target/line pkg/iroh/speed/line.c
(cd pkg/iroh/interop && cargo build --release --locked --no-default-features)
CARGO_PROFILE_RELEASE_LTO=fat CARGO_PROFILE_RELEASE_CODEGEN_UNITS=1 CARGO_PROFILE_RELEASE_STRIP=true \
    cargo install iroh-relay --version =1.7.0 --features server --locked --root target
pkg/iroh/speed/measure.py 6
```

`--no-default-features` leaves out iroh's lookup server. Only the tests need it, and it would count as iroh's memory. The tests want the program built without that flag.

`pkg/iroh/speed/measure.py 15 longer` does the runs over 40 seconds, in 23 minutes.
