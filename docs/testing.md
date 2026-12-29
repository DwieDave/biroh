# Tests and CI

```sh
blood pkg fetch
blood test --skip-tag iroh
```

The first line gets the packages that `package.lock` names. Once is enough. The second leaves out the tests against iroh. The tests talk to 127.0.0.1 only.

## Against iroh

These tests need a small Rust program with iroh 1.7.0, in `pkg/iroh/interop`:

```sh
(cd pkg/iroh/interop && cargo build --release --locked)
IROH_INTEROP=pkg/iroh/interop/target/release/iroh-interop blood test
```

Without the program they fail. To leave them out, run `blood test --skip-tag iroh`.

The program is also a peer to try things with by hand. The top of its source lists what it can do. `serve --about TEXT` publishes a text beside its address, and `connect` prints it.

One more test talks to number zero's public servers, with keys made for it. It runs only with `IROH_N0=1`.

## CI

[CI](../.github/workflows/ci.yml) runs all tests, with the Rust program, for every push to `main` and every pull request. It uses Linux x86-64, Linux arm64 and macOS on Apple silicon.

The tests of QUIC itself, and the build of OpenSSL, are in [bquic](https://github.com/DwieDave/bquic/blob/main/docs/building.md).

GitHub often has no Mac free and gives that job up after 15 minutes, so a run may be red for that alone. For a release on macOS, `tools/check-macos.sh` counts, which does the same steps on your own Mac.

## Two versions

`tools/against-older.sh OLD NEW` lets two versions of biroh call each other, directly and through each other's relay over https. Both are programs built from `pkg/iroh/speed`. It takes a minute. It doesn't cover the move from the relay to a direct path.

## Test keys

Secret scanners report `pkg/iroh/live/testdata/key.pem`. It is a test key, used on 127.0.0.1 only, and protects nothing.
