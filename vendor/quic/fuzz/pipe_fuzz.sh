#!/bin/sh
# Builds pipe_fuzz.c with the address and undefined behaviour sanitizers and runs it: for every change of the
# pipe or of address discovery in quic_shim.c. Needs what native.sh built. First it puts faults into copies of the shim
# and stops if one goes unseen: one writes a byte too far, one loses bytes, one lets a peer flood us, one reads past a cut
# report, one takes reports nobody agreed to, one lets an old report win.
#     vendor/quic/fuzz/pipe_fuzz.sh [RUNS [SEED]]
set -eu
cd "$(dirname "$0")"
runs=${1:-500}
seed=${2:-0}
os=$([ "$(uname)" = Darwin ] && echo macos || echo linux)
work=$(mktemp -d "${TMPDIR:-/tmp}/pipe-fuzz.XXXXXX")
trap 'rm -rf "$work"' EXIT

build() { # folder with the shim, program, flags
    from=$1 out=$2
    shift 2
    ${CC:-clang} -std=c11 -g -O1 "$@" -I"$from" -I"../native/$os/include" pipe_fuzz.c -o "$out" \
        -L"../native/$os/lib" -lngtcp2_crypto_ossl -lngtcp2 -lssl -lcrypto -lpthread
}
sane="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"

fault() { # name, what in the shim, what instead
    mkdir "$work/$1"
    sed "s/$2/$3/" ../quic_shim.c > "$work/$1/quic_shim.c"
    if cmp -s ../quic_shim.c "$work/$1/quic_shim.c"; then echo "$1: the shim has no such line any more" >&2; exit 1; fi
    build "$work/$1" "$work/$1/fuzz" $sane
    if { "$work/$1/fuzz" 300 0 > "$work/log" 2>&1; } 2> /dev/null; then echo "$1: not seen" >&2; exit 1; fi
    echo "$1: seen ($(grep -m1 -o 'heap-buffer-overflow\|FAILED line.*' "$work/log"))"
}
fault too-far 'p->out_cap - p->out_len >= (size_t)len' 'p->out_cap - p->out_len + 1 >= (size_t)len'
fault lost 'p->out_len = \*sealed;' 'p->out_len = 0;'
fault flood 'p->updates++;' ';'
fault cut-report '|| n - len < ip + 2) return' ') return'
fault not-agreed 'bq_reading->agreed == 2 \&\&' ''
fault old-report 'if (number >= c->report_next)' 'if (1)'

build .. "$work/fuzz" $sane
"$work/fuzz" "$runs" "$seed"
# On Linux the address sanitizer looks for leaks too; on macOS a tool does, in a program without it.
if [ "$(uname)" = Darwin ]; then
    build .. "$work/plain"
    MallocStackLogging=1 leaks -quiet --atExit -- "$work/plain" 200 "$seed" > "$work/log" 2>&1 || { cat "$work/log" >&2; exit 1; }
    grep 'leaks for' "$work/log"
fi
