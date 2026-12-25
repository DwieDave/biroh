#!/usr/bin/env python3
"""Measures these packages beside iroh 1.7.0 on this machine and prints the tables of README.md, which says how to
build what it needs.

    pkg/iroh/speed/measure.py [ROUNDS]

Every single value goes to target/measured.json.

Everything runs on 127.0.0.1, ports 45000 to 45004. Ours and iroh's take turns, each round the other one begins, and
every value comes from newly started processes. A cell is the median of the rounds, with the lowest and the highest.
Besides that file it writes one temporary folder, and it ends only what it started. Let nothing else run meanwhile."""
import json, os, re, statistics, subprocess, sys, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../.."))
OURS = os.path.join(ROOT, "target/iroh_speed")
IROH = os.path.join(ROOT, "pkg/iroh/interop/target/release/iroh-interop")
IROH_RELAY = os.path.join(ROOT, "target/bin/iroh-relay")
PEMS = os.path.join(ROOT, "pkg/iroh/live/testdata")
KEYS = re.compile(r"key presses (alone|beside a stream)(?: of (\d+) MB/s| \((\d+) MB/s\))?: half within (\d+) us, 99 % within (\d+) us")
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


def keys(table, side, said):
    found = KEYS.findall(said)
    if len(found) != 2:
        sys.exit(f"{table}, {side}: {said}")
    for how, speed, other_speed, half, most in found:
        note(table, f"a key {how}, p50, us", side, half)
        note(table, f"a key {how}, p99, us", side, most)
        if how != "alone":
            note(table, "the stream beside it, MB/s", side, speed or other_speed)


def one_round(sides, folder):
    for side in sides:
        with Running() as programs:
            program = [OURS] if side == "ours" else [IROH]
            tail = ["direct"] if side == "ours" else []
            programs.start(*program, "take", *tail)
            keys("direct", side, run(*program, "keys", *tail))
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
    for name, how in (("direct", "direct"), ("over an http relay", "relayed"), ("over an https relay", "tls")):
        with Running() as programs:
            if how != "direct":
                relay(programs, "ours", "https" if how == "tls" else "http", folder)
            taker = programs.start(OURS, "take", how)
            run(OURS, "give", how)
            taker.kill()
            speeds = [int(s) for s in re.findall(r"bytes, (\d+) MB/s", taker.stdout.read())]
            note("stream", f"100 MiB {name}, MB/s", "ours", statistics.median(speeds))


def cell(values):
    show = (lambda v: f"{v:,.0f}") if statistics.median(values) >= 20 else (lambda v: f"{v:.2f}")
    return f"{show(statistics.median(values))} ({show(min(values))} to {show(max(values))})"


def verdict(ours, theirs):
    # A newly started pair differs from the next by some percent, so few rounds show big differences only.
    ratio = statistics.median(ours) / statistics.median(theirs)
    return "level" if 0.9 < ratio < 1.1 else f"{ratio:.2f}"


TITLES = {
    "direct": "A key press and its echo, direct",
    "relayed": "The same over an https relay: both ends are ours, only the relay changes",
    "relay": "The relay under load from iroh's own clients",
    "stream": "A stream by itself, ours only: a number, not a comparison",
}
rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 5
with tempfile.TemporaryDirectory() as folder:
    with open(os.path.join(folder, "chain.pem"), "w") as chain:
        for name in ("cert.pem", "ca.pem"):
            with open(os.path.join(PEMS, name)) as pem:
                chain.write(pem.read())
    for i in range(rounds):
        one_round(("ours", "iroh") if i % 2 == 0 else ("iroh", "ours"), folder)
        with open(os.path.join(ROOT, "target/measured.json"), "w") as f:
            json.dump(results, f, indent=1)
        print(f"round {i + 1} of {rounds}", file=sys.stderr)
for table, rows in results.items():
    print(f"\n**{TITLES[table]}** ({rounds} rounds)\n")
    if table == "stream":
        print("| | ours |\n|---|--:|")
        for row, got in rows.items():
            print(f"| {row} | {cell(got['ours'])} |")
        continue
    theirs = {"direct": "iroh 1.7.0", "relayed": "iroh-relay 1.7.0", "relay": "iroh-relay 1.7.0"}[table]
    print(f"| | {'ours' if table == 'direct' else 'our relay'} | {theirs} | ours ÷ iroh's |\n|---|--:|--:|--:|")
    for row, got in rows.items():
        print(f"| {row} | {cell(got['ours'])} | {cell(got['iroh'])} | {verdict(got['ours'], got['iroh'])} |")
