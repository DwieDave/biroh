#!/usr/bin/env python3
"""Measures these packages beside iroh 1.7.0 on this machine and prints the tables of docs/benchmarks.md, which says how to
build what it needs.

    pkg/iroh/speed/measure.py [ROUNDS [longer] [ours] [more] [from=N]]

With "longer" it does only the line of 100 ms, for 40 seconds instead of 12, and also says when each late key was pressed.

Every single value goes to target/measured.json, or target/measured-40s.json, after each round. With 0 rounds it only prints the tables of that file, such as
after a run that stopped. With "ours" iroh is left out, to compare two versions of ours.
With "more" ours goes over the line of 100 ms with CUBIC as well, and with "longer" over the other two lines too.
"from=N" counts the rounds from N on, for a script that asks for one at a time: who begins goes by that number.

Everything runs on this machine's loopback, ports 45000 to 45004. Ours and iroh's take turns, each round another one begins, and
every value comes from newly started processes. A cell is the median of the rounds, with the lowest and the highest.
Besides that file it writes one temporary folder, and it ends only what it started. Let nothing else run meanwhile."""
import json, os, re, statistics, subprocess, sys, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../.."))
OURS = os.path.join(ROOT, "target/iroh_speed")
IROH = os.path.join(ROOT, "pkg/iroh/interop/target/release/iroh-interop")
IROH_RELAY = os.path.join(ROOT, "target/bin/iroh-relay")
LINE = os.path.join(ROOT, "target/line")
# Milliseconds one way, bytes a second, and bytes that may wait.
LINES = {"long": ["50"], "longer": ["50"], "narrow": ["20", "2500000", "1250000"], "short": ["20", "2500000", "250000"]}
LINES.update({"narrow, 40 s": LINES["narrow"], "short, 40 s": LINES["short"]})
PEMS = os.path.join(ROOT, "pkg/iroh/live/testdata")
KEYS = re.compile(r"(\d+) key presses (alone|beside a stream)(?: of (\d+) MB/s| \((\d+) MB/s\))?: half within (\d+) us, 99 % within (\d+) us, the slowest (\d+) us")
LATE = "keys beside a stream above 105 ms, [pressed at, took], ms"
LARGER = ", loopback only, larger packets"
results = {}


def note(table, row, side, value):
    results.setdefault(table, {}).setdefault(row, {}).setdefault(side, []).append(float(value))


class Running:
    """Programs that are ended when the block is left."""
    def __enter__(self):
        self.all = []
        return self

    def start(self, *args):
        p = subprocess.Popen(args, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.all.append(p)
        time.sleep(1)
        if p.poll() is not None:
            sys.exit(f"{' '.join(args)} ended: {p.stdout.read()}")
        return p

    def __exit__(self, *_):
        for p in reversed(self.all):
            p.kill()
            p.wait()


def run(*args):
    done = subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
    if done.returncode != 0:
        sys.exit(f"{' '.join(args)} failed: {done.stdout}")
    return done.stdout


def url_of(scheme):
    # A login is signed for the relay's URL, so this is the one iroh_speed gives its relay.
    return "http://127.0.0.1:45000" if scheme == "http" else "https://localhost:45000"


def relay(programs, side, scheme, folder):
    if side == "ours":
        return programs.start(OURS, "relay", "tls" if scheme == "https" else "relayed")
    config = 'enable_metrics = false\nrelay_urls = ["%s/"]\n' % url_of(scheme)
    if scheme == "http":
        config += 'http_bind_addr = "127.0.0.1:45000"\n'
    else:
        config += 'http_bind_addr = "127.0.0.1:45004"\n[tls]\nhttps_bind_addr = "127.0.0.1:45000"\ncert_mode = "Manual"\n'
        config += 'manual_cert_path = "%s/chain.pem"\nmanual_key_path = "%s/key.pem"\n' % (folder, PEMS)
    path = os.path.join(folder, "relay.toml")
    with open(path, "w") as f:
        f.write(config)
    return programs.start(IROH_RELAY, "--config-path", path)


def ps(p, what):
    return subprocess.run(["ps", "-o", what + "=", "-p", str(p.pid)], capture_output=True, text=True).stdout.strip()


def cpu(p):
    seconds = 0.0
    for part in ps(p, "time").replace(",", ".").split(":"):
        seconds = seconds * 60 + float(part)
    return seconds


def keys(table, side, said, mark=""):
    found = KEYS.findall(said)
    if len(found) != 2:
        sys.exit(f"{table}, {side}: {said}")
    for _, how, speed, other_speed, half, most, _ in found:
        note(table, f"a key {how}, p50, us{mark}", side, half)
        note(table, f"a key {how}, p99, us{mark}", side, most)
        if how != "alone":
            note(table, f"the stream beside it, MB/s{mark}", side, speed or other_speed)


def megabytes(p):
    return int(ps(p, "rss") or 0) / 1024


def lost_in_kernel():
    """UDP packets this Mac dropped since it started because a program did not take them in time. It tells nobody else."""
    said = subprocess.run(["netstat", "-s", "-p", "udp"], capture_output=True, text=True).stdout
    return int(re.search(r"(\d+) dropped due to full socket buffers", said).group(1))


def by_line(table, side, more, pauses=False, tries=3):
    """A key beside a stream for 12 seconds, or 40 for `longer`, through line.c. With `pauses` only what memory that takes counts."""
    word = "longer" if table == "longer" or table.endswith("40 s") else "long"
    if side == "iroh":
        take, press = [IROH, "take", "--shaped"] + ["--pauses"] * pauses, [IROH, "keys", f"--{word}", "--port", "45003"]
    else:
        take, press = [OURS, "take", "shaped", "1452", *more] + ["pauses"] * pauses, [OURS, "keys", "shaped", word, "1452", *more]
    lost = lost_in_kernel()
    with Running() as programs:
        between = programs.start(LINE, *LINES[table])
        reader = programs.start(*take)
        rest = megabytes(reader)
        sender = programs.start(*press)
        most = {reader: 0, sender: 0}
        while sender.poll() is None:
            for p in most:
                most[p] = max(most[p], megabytes(p))
            time.sleep(0.1)
        said = sender.stdout.read()
        reader.wait(5)
        speed = re.search(r"(\d+) kB/s after the first 2 s", reader.stdout.read())
        between.terminate()
        passed = between.stdout.read()
        if sender.returncode != 0 or speed is None or passed.count(" 0 no room") != 2:
            sys.exit(f"{table}, {side}: {said}{passed}")
    lost = lost_in_kernel() - lost
    if table.startswith("long") and lost:
        # It counts for the whole Mac, so it may have been another program's.
        said = f"{table}, {side}: the line is to lose nothing, and macOS dropped {lost} packets"
        if tries == 1:
            sys.exit(said + ", for the third time")
        print(said + "; once more", file=sys.stderr)
        return by_line(table, side, more, pauses, tries - 1)
    if pauses:
        note(table, "memory of the reader when it stops for 3 s, most, MB", side, most[reader])
        note(table, "memory of its sender, most, MB", side, most[sender])
        return
    alone, beside = KEYS.findall(said)
    note(table, "a key alone, p50, ms", side, int(alone[4]) / 1000)
    note(table, "a key beside a stream, p50, ms", side, int(beside[4]) / 1000)
    note(table, "a key beside a stream, the slowest, ms", side, int(beside[6]) / 1000)
    note(table, "how many keys that were", side, beside[0])
    note(table, "the stream beside it after its first 2 s, MB/s", side, int(speed.group(1)) / 1000)
    if word == "longer":
        late = re.findall(r"over 105 ms, pressed at ms:took ms:(.*)", said)[1]
        results[table].setdefault(LATE, {}).setdefault(side, []).append([[int(a), int(b)] for a, b in re.findall(r"(\d+):(\d+)", late)])
    if not table.startswith("long"):
        note(table, "packets the full queue dropped", side, sum(int(n) for n in re.findall(r"dropped (\d+) queue full", passed)))
        note(table, "packets macOS dropped", side, lost)
    else:
        note(table, "memory of the reader before anybody calls, MB", side, rest)
        note(table, "memory of the reader, most, MB", side, most[reader])
        note(table, "memory of the sender, most, MB", side, most[sender])


def turned(runs, i):
    if alone:
        runs = [r for r in runs if r != "iroh" and r[0] != "iroh"]
    return runs[i % len(runs):] + runs[:i % len(runs)]


def one_round(i, folder):
    sides = turned(("ours", "iroh"), i)
    direct = [("ours", [OURS], ["direct", "1452"], ""), ("other", [OURS], ["direct", "1452", "cubic"], ""), ("iroh", [IROH], [], "")]
    for side, program, tail, mark in turned(direct, i) + [("ours", [OURS], ["direct"], LARGER)]:
        with Running() as programs:
            programs.start(*program, "take", *tail)
            keys("direct", side, run(*program, "keys", *tail), mark)
    for pauses in (False, True):
        for side, more in turned([("ours", []), ("other", ["window=10000000"]), ("iroh", [])] + [("cubic", ["cubic"])] * (also and not pauses), i):
            by_line("long", side, more, pauses)
    for table in ("narrow", "short"):
        for side, more in turned([("ours", []), ("other", ["cubic"]), ("iroh", [])], i):
            by_line(table, side, more)
    for side in sides:
        with Running() as programs:
            relay(programs, side, "https", folder)
            programs.start(OURS, "take", "tls")
            keys("relayed", side, run(OURS, "keys", "tls"))
    for scheme in ("http", "https"):
        for side in sides:
            reach = ["--relay", url_of(scheme), "--token", "speed"]
            if scheme == "https":
                reach += ["--ca", os.path.join(PEMS, "ca.pem")]
            for name, pairs, window, size in (("16,000-byte packets", 20, 4, 16_000), ("1,200-byte packets", 20, 8, 1_200)):
                with Running() as programs:
                    p = relay(programs, side, scheme, folder)
                    before = cpu(p)
                    said = run(IROH, "load", *reach, "--pairs", str(pairs), "--window", str(window), "--size", str(size), "--seconds", "4")
                    used, mbit = cpu(p) - before, float(re.search(r"mbit_s (\d+)", said).group(1))
                    note("relay", f"{scheme}, {name}, Gbit/s", side, mbit / 1000)
                    note("relay", f"{scheme}, {name}, CPU of the relay, ms per Gbit", side, used * 1e6 / (mbit * 4))
            with Running() as programs:
                p = relay(programs, side, scheme, folder)
                programs.start(IROH, "idle", *reach, "--clients", "500", "--seconds", "20")
                time.sleep(4)
                note("relay", f"{scheme}, memory with 500 idle clients, MB", side, int(ps(p, "rss")) / 1024)
    streams = [("direct, MB/s", ["direct", "1452"]), ("direct, MB/s" + LARGER, ["direct"]),
               ("over an http relay, MB/s", ["relayed"]), ("over an https relay, MB/s", ["tls"])]
    for name, (how, *size) in streams if i % 2 == 0 else streams[::-1]:
        with Running() as programs:
            if how != "direct":
                relay(programs, "ours", "https" if how == "tls" else "http", folder)
            taker = programs.start(OURS, "take", how, *size)
            run(OURS, "give", how, *size)
            taker.kill()
            speeds = [int(s) for s in re.findall(r"bytes, (\d+) MB/s", taker.stdout.read())]
            note("stream", f"100 MiB {name}", "ours", statistics.median(speeds))


def cell(values):
    show = (lambda v: f"{v:,.0f}") if statistics.median(values) >= 20 else (lambda v: f"{v:.2f}")
    return f"{show(statistics.median(values))} ({show(min(values))} to {show(max(values))})"


def verdict(ours, theirs):
    # A newly started pair differs from the next by some percent, so few rounds show big differences only.
    if not statistics.median(theirs):
        return "–"
    ratio = statistics.median(ours) / statistics.median(theirs)
    return "level" if 0.9 < ratio < 1.1 else f"{ratio:.2f}"


def better(row):
    if row.startswith("how many"):
        return ""
    return "higher" if "MB/s" in row or "Gbit/s" in row else "lower"


TITLES = {
    "direct": "A key press and its echo, direct",
    "long": "A line of 100 ms there and back",
    "longer": "The same line for 40 seconds instead of 12",
    "narrow": "A line of 20 Mbit/s and 40 ms there and back, before which 1.25 MB can wait",
    "short": "The same line, before which 250 kB can wait",
    "narrow, 40 s": "The line of 20 Mbit/s with 1.25 MB before it, for 40 seconds",
    "short, 40 s": "The line of 20 Mbit/s with 250 kB before it, for 40 seconds",
    "relayed": "The same over an https relay: both ends are ours, only the relay changes",
    "relay": "The relay under load from iroh's own clients",
    "stream": "A stream by itself, ours only: a number, not a comparison",
}
NOTES = {
    "direct": "On loopback our packets grow to 8,940 bytes and iroh's stop at 1,452. Ethernet and Wi-Fi give both about 1,452, so ours "
              "are held to that in the rows beside iroh's. Those marked \"loopback only, larger packets\" are ours without the limit "
              "and say nothing about a real network. Congestion control differs as well, BBR in ours and CUBIC in iroh: the default of each. "
              "The column with CUBIC shows what of the difference is that.",
    "long": "Through [`line.c`](pkg/iroh/speed/line.c), which holds every packet for 50 ms each way and loses none. Nor did macOS: a run in which it dropped a packet was done again. A stream carries at most its "
            "window per round trip: 12.5 MB/s with the 1.25 MB that ours and iroh start with, 100 MB/s with 10 MB, which is a setting.",
    "narrow": "Through the same program. Where a line is the narrow place, congestion control decides how long the queue before it gets, and a "
              "key waits behind it. The queue here is as large as a stream's window, so it never overflows and nothing tells CUBIC to slow "
              "down: the case that suits BBR best.",
    "short": "A queue of 100 ms. What does not fit is dropped, which is what CUBIC goes by.",
    "relayed": "Packets between the two ends have up to 8,940 bytes here. They travel inside TCP, so Ethernet does not cut them.",
    "stream": "The first row is held to packets of 1,452 bytes, as on Ethernet and Wi-Fi. \"Loopback only\" is as above.",
}
rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 5
longer, alone, also = (word in sys.argv[2:] for word in ("longer", "ours", "more"))
first = sum(int(word[5:]) for word in sys.argv[2:] if word.startswith("from="))
MEASURED = os.path.join(ROOT, "target/measured-40s.json" if longer else "target/measured.json")
if rounds == 0:
    with open(MEASURED) as f:
        results = json.load(f)
with tempfile.TemporaryDirectory() as folder:
    with open(os.path.join(folder, "chain.pem"), "w") as chain:
        for name in ("cert.pem", "ca.pem"):
            with open(os.path.join(PEMS, name)) as pem:
                chain.write(pem.read())
    for i in range(rounds):
        if longer:
            for table in ["longer"] + ["narrow, 40 s", "short, 40 s"] * also:
                for side, more in turned([("ours", []), ("iroh", [])] + [("cubic", ["cubic"])] * also, first + i):
                    by_line(table, side, more)
        else:
            one_round(first + i, folder)
        with open(MEASURED, "w") as f:
            json.dump(results, f, indent=1)
        print(f"round {i + 1} of {rounds}", file=sys.stderr)
for table, rows in results.items():
    late = rows.pop(LATE, None)
    print(f"\n**{TITLES.get(table, table)}** ({max(len(v) for got in rows.values() for v in got.values())} rounds)\n")
    if table in NOTES:
        print(NOTES[table] + "\n")
    if table == "stream":
        print("| | better | ours |\n|---|---|--:|")
        for row, got in rows.items():
            print(f"| {row} | {better(row)} | {cell(got['ours'])} |")
        continue
    other = {"direct": "ours with CUBIC", "long": "ours, window up to 10 MB", "narrow": "ours with CUBIC", "short": "ours with CUBIC"}.get(table)
    relays = table.startswith("relay")
    names = ["our relay" if relays else "ours"] + ([other] if other else []) + ["iroh-relay 1.7.0" if relays else "iroh 1.7.0"]
    cubic = any("cubic" in got for got in rows.values())
    names += ["ours with CUBIC"] * cubic
    print(f"| | better | {' | '.join(names)} | ours ÷ iroh's |\n|---|---|{'--:|' * (len(names) + 1)}")
    for side, runs in (late or {}).items():
        print(f"late keys, {side}: {runs}", file=sys.stderr)
    for row, got in rows.items():
        cells = [cell(got[side]) if side in got else "–" for side in (["ours", "other", "iroh"] if other else ["ours", "iroh"]) + ["cubic"] * cubic]
        print(f"| {row} | {better(row)} | {' | '.join(cells)} | {verdict(got['ours'], got['iroh']) if 'iroh' in got and better(row) else '–'} |")
