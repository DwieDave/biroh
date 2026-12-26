# Benchmarks

biroh 0.3 beside iroh 1.7.0. 0.3's default for `congestion` is `.Cubic`, as in iroh, and `.Bbr` is a setting, so the tables show both.

- **Where:** one Mac talking to itself, an Apple M5 Pro with 18 cores and Blood 0.0.23. The "lines" are a small program, [`line.c`](../pkg/iroh/speed/line.c), that holds packets back. None of this is a real network.
- **When:** 26 December 2026, by day, while other work ran on the same Mac. That makes everything slower and the numbers rougher. It is the same for both sides, so read the comparison and not the speed.
- **What:** biroh at commit `379640d` with bquic v0.1.0. iroh's endpoints are `pkg/iroh/interop`, its relay is `iroh-relay` 1.7.0.

## A message during a large transfer

One connection carries a transfer. Beside it, short messages go to the other end and come back. The times are for there and back.

Every side ran at the same moment, each over a simulated line of its own. A cell is the median of these runs. The last two columns compare the runs of the same moment: the median of the differences, how many of the pairs biroh won, and the verdict. **Ahead** or **behind** means that a two-sided sign test is clear at 5 % and that the difference is at least 0.5 %. Everything else is level.

| line | | biroh | with `.Bbr` | iroh 1.7.0 | biroh against iroh | with `.Bbr` against iroh |
|---|---|--:|--:|--:|---|---|
| 20 Mbit/s, 40 ms, long queue (1.25 MB), 12 s | median message, ms | 408 | 99.2 | 459 | -10.4 %, 26 of 30, ahead | -78.5 %, 30 of 30, ahead |
|  | slowest message, ms | 526 | 239 | 549 | -4.2 %, 19 of 30, level | -55.7 %, 30 of 30, ahead |
|  | transfer, MB/s | 2.442 | 2.289 | 2.442 | 0.0 %, 7 of 30, level | -6.2 %, 0 of 30, **behind** |
| the same, 40 s | median message, ms | 456 | 95.2 | 477 | -4.5 %, 20 of 20, ahead | -79.9 %, 20 of 20, ahead |
|  | slowest message, ms | 569 | 283 | 586 | -5.1 %, 13 of 20, level | -53.1 %, 20 of 20, ahead |
|  | transfer, MB/s | 2.442 | 2.324 | 2.442 | 0.0 %, 1 of 20, level | -4.8 %, 0 of 20, **behind** |
| 20 Mbit/s, 40 ms, short queue (250 kB), 12 s | median message, ms | 110.5 | 90.9 | 110.9 | -1.6 %, 22 of 30, ahead | -18.8 %, 28 of 30, ahead |
|  | slowest message, ms | 273 | 273 | 284 | +0.4 %, 14 of 30, level | -6.6 %, 19 of 30, level |
|  | transfer, MB/s | 2.212 | 2.139 | 2.205 | +0.7 %, 21 of 30, ahead | -4.2 %, 4 of 30, **behind** |
| the same, 40 s | median message, ms | 111.8 | 99.7 | 113.6 | -1.2 %, 9 of 14, level | -11.2 %, 13 of 14, ahead |
|  | slowest message, ms | 316 | 311 | 328 | -7.3 %, 9 of 14, level | +0.7 %, 7 of 14, level |
|  | transfer, MB/s | 2.087 | 2.062 | 2.069 | +1.3 %, 12 of 14, ahead | -1.3 %, 3 of 14, level |
| 20 Mbit/s, 100 ms, very short queue (30 kB), 12 s | median message, ms | 116.4 | 118.8 | 122.5 | -5.1 %, 29 of 30, ahead | -3.9 %, 27 of 30, ahead |
|  | slowest message, ms | 257 | 268 | 276 | -3.3 %, 20 of 30, level | +1.7 %, 14 of 30, level |
|  | transfer, MB/s | 0.507 | 0.718 | 0.464 | +5.2 %, 18 of 30, level | +54.6 %, 30 of 30, ahead |
| 100 ms, 12 s | median message, ms | 121.1 | 118.3 | 126.1 | -1.7 %, 25 of 30, ahead | -4.0 %, 27 of 30, ahead |
|  | slowest message, ms | 305 | 308 | 308 | -4.9 %, 21 of 30, ahead | -7.6 %, 20 of 30, level |
|  | transfer, MB/s | 7.94 | 7.29 | 8.06 | +1.6 %, 18 of 30, level | -7.4 %, 2 of 30, **behind** |
| 100 ms, 40 s | median message, ms | 106.5 | 106.2 | 108.6 | -1.8 %, 19 of 20, ahead | -2.1 %, 19 of 20, ahead |
|  | slowest message, ms | 288 | 281 | 288 | +2.6 %, 8 of 20, level | +3.9 %, 7 of 20, level |
|  | transfer, MB/s | 9.40 | 8.82 | 9.29 | +2.5 %, 20 of 20, ahead | -5.0 %, 0 of 20, **behind** |

- **The default is behind iroh in none of the 21 rows.** It is ahead in 10 and level in 11. One of the level rows owes that to the 0.5 %: the transfer with a long queue over 40 seconds was 0.04 % slower, and won 1 pair of 20, with 7 equal. We added the 0.5 % after the first rows, because of such a case.
- **`.Bbr` is behind with its transfer on five of the seven lines,** by 4 to 7 %, and level on the sixth. With a queue of only 20 packets it is 55 % faster.
- **The weakest rows** are those of the short queue over 40 seconds. 16 of its 30 groups were left out because the Mac was too busy. Two of 32 were left out on the line with the very short queue.

The Mac's load was 28 to 55 on five of the lines, and up to 93 on the last two that were measured, the short queue over 40 seconds and the very short one. They ran from 15:30 to 16:13 UTC. Every value is in [`measured-pairs.json`](../pkg/iroh/speed/measured-pairs.json), which also has v0.2.2 in the same pairs. What changes for whoever comes from there is in the [changes](changes.md#030).

<!-- From measured-sending.json: messages direct, messages over an https relay, memory. -->

## The relay under load

20 pairs of iroh's own clients send through one relay for 4 seconds. The relay, the senders and the readers share the Mac. `step` is one thread with up to three helpers, and `run` has the number of threads given. iroh's relay ran as it comes, with a thread for each core. A cell is the median of 11 or 12 runs, for the memory of 9.

| | better | `step` | `run(1)` | `run(2)` | `run(18)` | iroh-relay 1.7.0 |
|---|---|--:|--:|--:|--:|--:|
| https, 16,000-byte packets, Gbit/s | higher | 10.5 | 7.4 | 10.9 | 16.2 | 12.7 |
| https, 1,200-byte packets, Gbit/s | higher | 1.82 | 1.91 | 2.33 | 2.15 | 1.18 |
| http, 16,000-byte packets, Gbit/s | higher | 13.6 | 11.6 | 15.6 | 17.3 | 12.6 |
| http, 1,200-byte packets, Gbit/s | higher | 2.55 | 2.24 | 2.09 | 2.18 | 1.19 |
| https, 16,000-byte packets, CPU ms per Gbit | lower | 141 | 109 | 125 | 208 | 266 |
| https, 1,200-byte packets, CPU ms per Gbit | lower | 389 | 367 | 524 | 1,087 | 2,363 |
| http, 16,000-byte packets, CPU ms per Gbit | lower | 51 | 52 | 68 | 124 | 180 |
| http, 1,200-byte packets, CPU ms per Gbit | lower | 295 | 299 | 454 | 915 | 1,889 |
| https, memory with 500 idle clients, MB | lower | 22.6 | 23.0 | 23.1 | 25.4 | 32.8 |
| http, memory with 500 idle clients, MB | lower | 4.3 | 4.7 | 4.8 | 7.1 | 28.0 |

With a thread for each core our relay passes on more than iroh's in every row. With large packets over https, one thread passes on less than iroh's, in all 12 runs. `step` and two threads were slower in the median but not in every run, which is no clear difference. [Running your own](relays.md#running-your-own) says how many threads to take.

Measured from 14:54 to 15:30 UTC. Every value is in [`measured-relay.json`](../pkg/iroh/speed/measured-relay.json).

## Not measured again

These numbers exist only for 0.2, whose QUIC was ngtcp2. They are on [0.2's page](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md) and may be different now:

- [how two connections share a line](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md#sharing-a-line). 0.2's BBR took about four fifths of a line with a short queue from a CUBIC connection.
- [a stream by itself](https://github.com/DwieDave/biroh/blob/72646cc/docs/benchmarks.md#a-stream-by-itself), direct and over a relay.

## Measuring it yourself

This takes about half an hour in which nothing else should run:

```sh
blood build iroh_speed.main -o target/iroh_speed
cc -O2 -o target/line pkg/iroh/speed/line.c
(cd pkg/iroh/interop && cargo build --release --locked --no-default-features)
CARGO_PROFILE_RELEASE_LTO=fat CARGO_PROFILE_RELEASE_CODEGEN_UNITS=1 CARGO_PROFILE_RELEASE_STRIP=true \
    cargo install iroh-relay --version =1.7.0 --features server --locked --root target
pkg/iroh/speed/measure.py 6
```

`--no-default-features` leaves out iroh's lookup server. Only the tests need it, and it would count as iroh's memory. The tests want the program built without that flag.

`measure.py` lets the sides take turns. The script that ran them at the same moment for this page isn't in the repository, and its `line.c` also counted what passed in each second. `pkg/iroh/speed/beside.py` simulates how two connections share a line.
