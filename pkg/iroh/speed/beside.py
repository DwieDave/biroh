#!/usr/bin/env python3
"""What one connection leaves another that joins it, over 250 starts for each case. The table in docs/benchmarks.md comes from this.
It needs `blood build iroh_speed.main -o target/iroh_speed`, no network, and about 14 minutes on 12 cores.

    pkg/iroh/speed/beside.py [CORES | FILE]

Every single value goes to target/beside.json. With a FILE, such as beside.json here, it only prints the table of that one.

The line is made up: 100 Mbit/s, 20 ms each way. The random numbers in ngtcp2 differ each time, so the worst start does too."""
import json, os, statistics, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../..")
# When the second joins and when it ends, in ms. No two starts are alike.
STARTS = [(500 + i * 101, 70_000) for i in range(100)] + [(30_000 + i * 101, 90_000) for i in range(100)] + [(180_000 + i * 101, 240_000) for i in range(50)]
PAIRS = [("BBR", "CUBIC"), ("BBR", "BBR"), ("CUBIC", "CUBIC"), ("CUBIC", "BBR")]
WINDOWS = [1_250_000, 10_000_000]
QUEUES = [250_000, 2_500_000]

def start(case, at):
    first, joins, window, queue = case
    words = ["beside", first.lower(), joins.lower(), *map(str, at), str(window), str(queue)]
    out = subprocess.run([os.path.join(ROOT, "target/iroh_speed"), *words], capture_output=True, text=True, check=True).stdout
    return [int(x) / 10 for x in out.split()]

def run(cores):
    cases = [(*pair, window, queue) for queue in QUEUES for window in WINDOWS for pair in PAIRS]
    rows = []
    with ThreadPoolExecutor(cores) as pool:
        for case in cases:
            got = list(pool.map(lambda at: start(case, at), STARTS))
            rows.append({"first": case[0], "joins": case[1], "window": case[2], "queue": case[3], "joined at, ms": [at for at, _ in STARTS],
                         "in its first 15 s, %": [g[2] for g in got], "after that, %": [g[1] for g in got], "the first's part then, %": [g[0] for g in got]})
            print(f"{len(rows)} of {len(cases)}", file=sys.stderr, flush=True)
    with open(os.path.join(ROOT, "target/beside.json"), "w") as f:
        # One case a line: thousands of values one below the other help nobody.
        f.write("[\n" + ",\n".join(json.dumps(r) for r in rows) + "\n]\n")
    return rows

def cell(got): return f"{statistics.median(got):.0f} ({min(got):.0f} to {max(got):.0f})"

arg = sys.argv[1] if len(sys.argv) > 1 else str(os.cpu_count())
rows = run(int(arg)) if arg.isdigit() else json.load(open(arg))
print("| queue | stream window | the first | who joins | in its first 15 s | after that | under 10 % |\n|--:|--:|---|---|--:|--:|--:|")
for r in rows:
    got = r["after that, %"]
    print(f"| {r['queue'] / 1e6:g} MB | {r['window'] / 1e6:g} MB | {r['first']} | {r['joins']} | {cell(r['in its first 15 s, %'])} | {cell(got)} | {sum(g < 10 for g in got)} of {len(got)} |")
