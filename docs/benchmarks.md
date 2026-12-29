# Benchmarks

biroh 0.3 beside iroh 1.7.0. 0.3's default for `congestion` is `.Cubic`, as in iroh, and `.Bbr` is a setting, so the tables show both.

- **Where:** one Mac talking to itself, an Apple M5 Pro with 18 cores and Blood 0.0.23. The "lines" are a small program, [`line.c`](../pkg/iroh/speed/line.c), that holds packets back. None of this is a real network.
- **When:** the lines and the relay on 26 December 2026, the lines over 40 seconds on 27 December, while other work ran on the same Mac. That makes everything slower and the numbers rougher. It is the same for both sides, so read the comparison and not the speed. The parts [without a line](#without-a-line-between), [through an https relay](#our-https-relay-and-irohs) and [memory](#memory) are from the night after, on a calm Mac.
- **What:** the lines over 40 seconds with biroh 0.3.1, those over 12 seconds with commit `1a47c04` and bquic v0.1.1, the calm parts with the same commit and v0.1.2, the [relay under load](#the-relay-under-load) with `379640d` and v0.1.0. 0.3.0 came with bquic v0.1.2, and 0.3.1 comes with v0.2.1. iroh's endpoints are `pkg/iroh/interop`, its relay is `iroh-relay` 1.7.0.

## A message during a large transfer

One connection carries a transfer. Beside it, short messages go to the other end and come back. The times are for there and back.

Every side ran at the same moment, each over a simulated line of its own. A cell is the median of these runs. The last two columns compare the runs of the same moment: the median of the differences as a share of the other side's median, how many of the pairs biroh won, and the verdict. **Ahead** or **behind** means that a two-sided sign test is clear at 5 % and that the difference is at least 0.5 %. Everything else is level.

**Over 40 seconds, with 0.3.1:**

| line | | biroh | with `.Bbr` | iroh 1.7.0 | biroh against iroh | with `.Bbr` against iroh |
|---|---|--:|--:|--:|---|---|
| 20 Mbit/s, 40 ms, long queue (1.25 MB) | median message, ms | 456 | 128.1 | 477 | -5.7 %, 16 of 16, ahead | -74.7 %, 16 of 16, ahead |
|  | slowest message, ms | 602 | 353 | 636 | -4.9 %, 12 of 16, level | -45.1 %, 15 of 16, ahead |
|  | transfer, MB/s | 2.442 | 2.316 | 2.442 | 0.0 %, 2 of 16, level | -4.9 %, 0 of 16, **behind** |
| 20 Mbit/s, 40 ms, short queue (250 kB) | median message, ms | 113.6 | 89.6 | 114.3 | -1.6 %, 12 of 20, level | -22.1 %, 20 of 20, ahead |
|  | slowest message, ms | 251 | 247 | 244 | +0.3 %, 9 of 20, level | -8.7 %, 14 of 20, level |
|  | transfer, MB/s | 2.354 | 2.316 | 2.345 | +0.1 %, 12 of 20, level | -1.8 %, 2 of 20, **behind** |
| 100 ms | median message, ms | 111.9 | 111.3 | 117.9 | -3.2 %, 20 of 20, ahead | -3.3 %, 20 of 20, ahead |
|  | slowest message, ms | 327 | 345 | 335 | +2.9 %, 9 of 20, level | +4.1 %, 6 of 20, level |
|  | transfer, MB/s | 8.78 | 8.79 | 8.56 | +2.7 %, 17 of 20, ahead | +2.7 %, 17 of 20, ahead |

**Over 12 seconds, measured before 0.3.1,** with `1a47c04` and bquic v0.1.1:

| line | | biroh | with `.Bbr` | iroh 1.7.0 | biroh against iroh | with `.Bbr` against iroh |
|---|---|--:|--:|--:|---|---|
| 20 Mbit/s, 40 ms, long queue (1.25 MB) | median message, ms | 433 | 94.7 | 459 | -6.5 %, 25 of 30, ahead | -79.2 %, 30 of 30, ahead |
|  | slowest message, ms | 520 | 216 | 541 | -4.2 %, 21 of 30, ahead | -62.0 %, 30 of 30, ahead |
|  | transfer, MB/s | 2.442 | 2.306 | 2.442 | 0.0 %, 3 of 30, level | -5.6 %, 0 of 30, **behind** |
| 20 Mbit/s, 40 ms, short queue (250 kB) | median message, ms | 115.0 | 83.7 | 116.5 | -2.2 %, 20 of 30, level | -30.3 %, 30 of 30, ahead |
|  | slowest message, ms | 210 | 178.7 | 227 | -2.1 %, 18 of 30, level | -19.5 %, 28 of 30, ahead |
|  | transfer, MB/s | 2.414 | 2.331 | 2.407 | 0.0 %, 15 of 30, level | -3.2 %, 0 of 30, **behind** |
| 20 Mbit/s, 100 ms, very short queue (30 kB) | median message, ms | 103.8 | 104.9 | 108.1 | -3.6 %, 30 of 30, ahead | -2.6 %, 29 of 30, ahead |
|  | slowest message, ms | 198.8 | 210 | 207 | -6.4 %, 19 of 30, level | -1.6 %, 16 of 30, level |
|  | transfer, MB/s | 1.074 | 1.556 | 1.006 | +3.5 %, 17 of 30, level | +31.9 %, 28 of 30, ahead |
| 100 ms | median message, ms | 102.7 | 102.9 | 104.2 | -1.1 %, 29 of 30, ahead | -1.3 %, 28 of 30, ahead |
|  | slowest message, ms | 223 | 208 | 217 | +2.8 %, 14 of 30, level | -4.1 %, 17 of 30, level |
|  | transfer, MB/s | 10.64 | 9.97 | 10.28 | +3.9 %, 28 of 30, ahead | -2.9 %, 11 of 30, level |

- **The default is behind iroh in none of the 21 rows.** It is ahead in 8 and level in 13. One of the level rows owes that to the 0.5 %, the transfer with a long queue over 12 seconds: biroh won 3 pairs of 30 and lost 13, with 14 equal and a difference of 0.00 %. We added the 0.5 % after the first rows, because of such a case.
- **`.Bbr` is behind with its transfer on every line of 20 Mbit/s,** by 2 to 6 %, except where only 20 packets can wait: there it is 32 % faster. On the line of 100 ms it is 3 % ahead over 40 seconds with 0.3.1, and was level over 12 seconds before.
- **The weakest rows** are those of the long queue over 40 seconds and of the very short queue. 14 of 30 groups and 8 of 38 were left out because the Mac was too busy. So were 4 of 24 on the line of 100 ms over 40 seconds, and 2 of 22 with the short queue.

The Mac's load in the runs that count was 28 to 95 over 40 seconds. Over 12 seconds it was 28 to 54 on three of the lines, and 42 to 99 with the very short queue. Every value is in [`measured-pairs.json`](../pkg/iroh/speed/measured-pairs.json), which also has v0.2.2 in the same pairs, and 0.3.0 with its default in those over 40 seconds. What changes for whoever comes from there is in the [changes](changes.md).

**The slowest message on the line of 100 ms, measured twice.** In the pairs above it came back later with 0.3.1 than with 0.3.0, by 9 %, in 15 of 20 pairs. By the rule above that is **behind**. So we ran this row again with 30 pairs, and beside them 30 with bquic v0.2.1 and v0.2.0 alone. The newer version was sooner in 16 of the 30 and in 17 of the 30, which is no difference. As a control, bquic v0.2.0 ran beside a second copy of itself, and the copy was sooner in 22 of 30, by 1.4 %. So a count like that comes about in this row by itself. The 9 % did not come back in the second run. That run was on a calmer Mac, load 18 to 72, so it doesn't show what happens at a load of 90.

## Without a line between

Both programs run on the same Mac and talk over loopback, which shows what the programs themselves cost. 20 rounds with the sides in turns, load 3 to 6. A cell is the median of the rounds. The comparison is made as above.

biroh's packets were held to 1,452 bytes with `max_packet`, which is also the most that iroh looks for. Without that, biroh takes up to 8,940 on loopback, and its transfer would look better than on a real line. The lines above were measured with the same limit.

| | biroh | with `.Bbr` | iroh 1.7.0 | biroh against iroh | with `.Bbr` against iroh |
|---|--:|--:|--:|---|---|
| median message during a transfer, ms | 0.305 | 0.285 | 3.36 | -90.7 %, 20 of 20, ahead | -90.4 %, 20 of 20, ahead |
| 99 % of them within, ms | 0.60 | 0.58 | 12.3 | -95.4 %, 20 of 20, ahead | -95.0 %, 20 of 20, ahead |
| transfer, MB/s | 1,059 | 1,056 | 321 | +230 %, 20 of 20, ahead | +229 %, 20 of 20, ahead |
| median message alone, ms | 0.083 | 0.084 | 0.141 | -41.5 %, 20 of 20, ahead | -40.4 %, 20 of 20, ahead |
| 99 % of them within, ms | 0.15 | 0.16 | 0.28 | -45.9 %, 20 of 20, ahead | -47.0 %, 19 of 20, ahead |

These rows don't have the slowest message of a run. In ten more rounds of the same night, the slowest message alone took about as long as iroh's. Those rounds also have v0.2.2 beside them.

**0.3.1 beside 0.3.0,** 20 rounds in turns on a calm Mac, load 5 to 16, both with the default. **Behind** here means behind 0.3.0. iroh's values are those of the table above, from another run.

| | 0.3.1 | 0.3.0 | 0.3.1 against 0.3.0 | iroh 1.7.0 |
|---|--:|--:|---|--:|
| median message during a transfer, ms | 0.296 | 0.321 | -7.5 %, 17 of 20, ahead | 3.36 |
| 99 % of them within, ms | 0.60 | 0.53 | +9.2 %, 8 of 20, level | 12.3 |
| transfer, MB/s | 1,198 | 1,060 | +13 %, 17 of 20, ahead | 321 |
| median message alone, ms | 0.091 | 0.088 | +2.3 %, 4 of 20, **behind** | 0.141 |
| 99 % of them within, ms | 0.25 | 0.17 | +14 %, 5 of 20, **behind** | 0.28 |

## Our https relay and iroh's

Here only the relay changes. Both ends are biroh in every column, on the same Mac as the relay, and every message goes through it over https. So these rows compare our relay with `iroh-relay` 1.7.0 and say nothing about iroh's endpoints, which we didn't measure over a relay. 20 rounds in the same night, load 3 to 6.

| | our relay | our relay, ends with `.Bbr` | iroh's relay | ours against iroh's | with `.Bbr` against iroh's |
|---|--:|--:|--:|---|---|
| median message alone, ms | 0.194 | 0.196 | 0.175 | +8.6 %, 4 of 20, **behind** | +8.6 %, 3 of 20, **behind** |
| 99 % of them within, ms | 0.33 | 0.37 | 0.36 | -6.3 %, 11 of 20, level | +3.6 %, 8 of 20, level |
| median message during a transfer, ms | 0.293 | 0.292 | 0.578 | -49.5 %, 20 of 20, ahead | -49.6 %, 20 of 20, ahead |
| 99 % of them within, ms | 0.53 | 0.55 | 1.08 | -51.1 %, 20 of 20, ahead | -49.4 %, 20 of 20, ahead |
| transfer, MB/s | 1,977 | 2,054 | 1,681 | +17.3 %, 20 of 20, ahead | +22.5 %, 20 of 20, ahead |

**A message alone takes longer through our relay than through iroh's,** by about 0.02 ms in the median. A second run of 20 rounds in the same night says the same: 0.196 against 0.178 ms, +10.4 %, 0 of 20. We tried a change to the relay that mends this and left it out, because a message during a transfer then took twice as long.

## Memory

A transfer of 12 seconds over a line of 100 ms, with messages beside it. 20 rounds on the calm Mac, load 3 to 6.

| | biroh | with `.Bbr` | iroh 1.7.0 | biroh against iroh |
|---|--:|--:|--:|---|
| the receiver before anybody calls, MB | 4.9 | 4.8 | 10.0 | -51.4 %, 20 of 20, ahead |
| the receiver, most, MB | 7.1 | 7.1 | 13.0 | -45.1 %, 20 of 20, ahead |
| the sender, most, MB | 10.6 | 10.6 | 15.3 | -30.6 %, 20 of 20, ahead |
| a receiver that stops reading for 3 s, most, MB | 11.0 | 11.0 | 14.2 | -22.1 %, 20 of 20, ahead |
| its sender, most, MB | 10.6 | 10.6 | 15.4 | -30.9 %, 20 of 20, ahead |

On the calm Mac the slowest message took 100.5 ms there, iroh's 113, and the transfer was 4 % faster, both in 20 of 20 rounds.

Every value of these three parts is in [`measured-sending.json`](../pkg/iroh/speed/measured-sending.json).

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

Every value is in [`measured-relay.json`](../pkg/iroh/speed/measured-relay.json).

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
