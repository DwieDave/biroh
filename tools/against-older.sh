#!/bin/sh
# Lets two versions of biroh talk: each calls the other directly, and through the other's relay over https.
#   tools/against-older.sh OLD NEW
# Both are programs built from pkg/iroh/speed. It takes about a minute, and the ports 45000 to 45002, which programs
# before 0.3.3 cannot change. So nothing may be measured with measure.py meanwhile.
set -eu
whole() { [ -x "$1" ] || { echo "no program: $1" >&2; exit 1; }; dir=$(cd "$(dirname "$1")" && pwd) && echo "$dir/$(basename "$1")"; }
old=$(whole "$1")
new=$(whole "$2")
# The relay's certificate is read from here.
cd "$(dirname "$0")/.."
started=
trap 'kill $started 2>/dev/null || true' EXIT

# $1 answers, and is the relay; $2 calls.
meet() {
    for how in direct tls; do
        started=
        if [ $how = tls ]; then
            "$1" relay tls & started=$!
            sleep 1
        fi
        "$1" take $how & started="$started $!"
        sleep 1
        # One that ended by itself found its port taken.
        for p in $started; do kill -0 $p 2>/dev/null || { echo "FAILED: $1 did not start"; exit 1; }; done
        # A call that nobody answers would wait for ever.
        perl -e 'alarm shift; exec @ARGV or die' 60 "$2" keys $how || { echo "FAILED: $2 calls $1, $how"; exit 1; }
        kill $started 2>/dev/null || true
        wait $started 2>/dev/null || true
        echo "ok: $2 calls $1, $how"
    done
}
meet "$old" "$new"
meet "$new" "$old"
