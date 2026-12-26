# Tests and CI

```sh
blood pkg fetch
blood test
```

The first line gets the packages that `package.lock` names. Once is enough. The tests talk to 127.0.0.1 only.

## Against iroh

These tests need a small Rust program with iroh 1.7.0, in `pkg/iroh/interop`:

```sh
(cd pkg/iroh/interop && cargo build --release --locked)
IROH_INTEROP=pkg/iroh/interop/target/release/iroh-interop blood test
```

Without the program they pass and test nothing. With `IROH_INTEROP` set they fail if it isn't there.

One more test talks to number zero's public servers, with keys made for it. It runs only with `IROH_N0=1`.

## CI

[CI](../.github/workflows/ci.yml) runs all tests, with the Rust program, for every push to `main` and every pull request. It uses Linux x86-64, Linux arm64 and macOS on Apple silicon.

It also builds the C libraries twice on each system and compares the two. On Linux x86-64 they also have to match those in the repository to the byte. The tests use the libraries in the repository, only on Linux arm64 those just built.

GitHub often has no Mac free and gives that job up after 15 minutes, so a run may be red for that alone. For a release on macOS, `tools/check-macos.sh` counts. It does the same steps on your own Mac and is stricter about the libraries.

## Test keys

Secret scanners report `pkg/iroh/live/testdata/key.pem` and the private keys in `vendor/quic/*_tests.blood` and `vendor/quic/fuzz/pipe_fuzz.c`. They are test keys, used on 127.0.0.1 only, and protect nothing.
