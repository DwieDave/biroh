#!/usr/bin/env python3
"""How long a connection takes to go direct again after one end's network has changed, and what is lost meanwhile.

    pkg/iroh/speed/moved.py RELAY ROUNDS [quiet] NAME=PROGRAM...

RELAY is an `iroh_speed`, whose relay serves every side. A PROGRAM is an `iroh_speed`, or an `iroh-interop`, which is known by its name.
The sides take turns. Every round is one change and has processes of its own. With `quiet` nobody tells the end that moves.

Nothing on this machine is changed: the direct way goes through this program. The end that moves has IPv6 only and the other IPv4 only, so
neither finds a way past it. At the change what the moving end sends comes from another port, and what is sent to the old one is dropped, as
when a phone goes from one network to another. The other end sends a numbered message every 5 ms.

One line of JSON for each round, times in ms since the change:
  direct    the first of 10 messages within 100 ms that go through the new port; null: never
  gap       the longest time without a message for the end that moves
  lost      messages sent after the change that never came
  relayed   messages that came although they were sent after the change and before `direct`: by the relay
  dead      packets sent to the old port after the change
  fair      false: before the change too few packets went through here, so the round counts for nothing"""
import json, os, select, socket, subprocess, sys, threading, time

STEADY, AFTER, MS = 5, 20, 1_000_000

def free(kind, host, stream=False):
    s = socket.socket(kind, socket.SOCK_STREAM if stream else socket.SOCK_DGRAM)
    s.bind((host, 0))
    return s

class Way(threading.Thread):
    """Both ports towards the end that stays, and the one towards the end that moves."""
    def __init__(self, stays, change):
        super().__init__(daemon=True)
        self.far, self.old, self.new = free(socket.AF_INET6, "::1"), free(socket.AF_INET, "127.0.0.1"), free(socket.AF_INET, "127.0.0.1")
        self.stays, self.change, self.over = ("127.0.0.1", stays), change, False
        self.before, self.after, self.dead = [], [], 0

    def run(self):
        mover = None
        while not self.over:
            for s in select.select([self.far, self.old, self.new], [], [], .1)[0]:
                try: packet, who = s.recvfrom(65_536)
                except OSError: continue
                now = time.time_ns()
                moved = now >= self.change
                try:
                    if s is self.far:
                        mover = who
                        (self.new if moved else self.old).sendto(packet, self.stays)
                    elif s is self.old and moved: self.dead += 1
                    elif mover:
                        (self.after if moved else self.before).append(now)
                        self.far.sendto(packet, mover)
                except OSError: pass

def words(program, what, relay, port, until, more):
    if "interop" in os.path.basename(program):
        return [program, what, "--at", f"http://127.0.0.1:{relay}", "--port", str(port), "--until", str(until), *(x for k, v in more.items() for x in ([f"--{k}", str(v)] if v else [f"--{k}"]))]
    return [program, what, "relayed", f"port={relay}", f"at={port}", f"until={until}", *(f"{k}={v}" if v else k for k, v in more.items())]

def once(relay_program, program, quiet):
    # Free now; the programs bind them in a moment.
    with free(socket.AF_INET, "127.0.0.1", True) as r, free(socket.AF_INET, "127.0.0.1") as s: relay, stays = r.getsockname()[1], s.getsockname()[1]
    change = time.time_ns() + (STEADY + 2) * 1000 * MS
    until = change + AFTER * 1000 * MS
    way = Way(stays, change)
    way.start()
    running = [subprocess.Popen([relay_program, "relay", "relayed", f"port={relay}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)]
    try:
        time.sleep(.7)
        running.append(subprocess.Popen(words(program, "tell", relay, stays, until, {"far": way.far.getsockname()[1]}), stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True))
        time.sleep(1)
        more = {"change": change, **({"quiet": None} if quiet else {})}
        hears = subprocess.Popen(words(program, "hear", relay, way.far.getsockname()[1], until, more), stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        running.append(hears)
        try: out, err = hears.communicate(timeout=STEADY + AFTER + 15)
        except subprocess.TimeoutExpired: return {"fair": False, "why": "the end that moves did not come to its end"}
        if hears.returncode: raise SystemExit(f"{program}: {err.strip()[-300:]}")
    finally:
        way.over = True
        for p in running:
            if p.poll() is None: p.terminate()
            p.wait(10)
    came = [tuple(map(int, line.split())) for line in out.splitlines()]
    direct = next((t for k, t in enumerate(way.after[:-9]) if way.after[k + 9] - t < 100 * MS), None)
    late = [m for m in came if m[1] >= change]
    # The last second does not count: those may still be on their way.
    numbers, last = {m[0] for m in late}, max((m[0] for m in came if m[1] < until - 1000 * MS), default=0)
    first = max((m[0] for m in came if m[1] < change), default=0) + 1
    times = [t for _, _, t in came if t >= change - 100 * MS]
    return {
        "direct": direct and round((direct - change) / MS, 1),
        "gap": round(max((b - a for a, b in zip(times, times[1:])), default=0) / MS, 1),
        "lost": sum(n not in numbers for n in range(first, last + 1)),
        "relayed": sum(m[1] < (direct or until) for m in late),
        "dead": way.dead,
        "fair": sum(t > change - 1000 * MS for t in way.before) >= 150,
    }

def main():
    relay, rounds, rest = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
    quiet = "quiet" in rest
    sides = [a.split("=", 1) for a in rest if a != "quiet"]
    for n in range(rounds):
        for name, program in (sides if n % 2 == 0 else sides[::-1]):
            print(json.dumps({"side": name, "round": n + 1, **once(relay, program, quiet)}), flush=True)

if __name__ == "__main__": main()
