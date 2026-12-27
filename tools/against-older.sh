#!/bin/sh
# Lets two versions of biroh talk: each calls the other directly, and through the other's relay over https.
#   tools/against-older.sh OLD NEW
# Both are programs built from pkg/iroh/speed. It takes the ports 45000 to 45002 and about a minute.
set -eu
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
        "$2" keys $how & caller=$!
        started="$started $caller"
        # A call that nobody answers would wait for ever.
        (sleep 60; kill $caller) >/dev/null 2>&1 & watch=$!
        wait $caller || { echo "FAILED: $2 calls $1, $how"; kill $watch; exit 1; }
        kill $watch $started 2>/dev/null || true
        wait 2>/dev/null || true
        echo "ok: $2 calls $1, $how"
    done
}
meet "$1" "$2"
meet "$2" "$1"
