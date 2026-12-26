# Linux on arm64

biroh's QUIC, [bquic](https://github.com/DwieDave/bquic), needs OpenSSL and brings it built for macOS on Apple silicon and for Linux on x86-64. On Linux on arm64 the linker finds the wrong one and fails. Libraries for arm64 are to come with a later version of bquic.

Until then, build OpenSSL and your program in a clone of biroh. You need Blood 0.0.23, git, curl, perl, make, patch and a C compiler.

```sh
git clone --branch v0.3.0 https://github.com/DwieDave/biroh.git
cd biroh
tools/bquic-here.sh
pkg/bquic/native/native.sh
```

The first script copies bquic into the clone and makes the packages use that copy. The second builds OpenSSL there. Building it inside a fetched package doesn't last: Blood puts that back to what its tag holds.

Then put your program into the clone, for example as `two`, and add that folder to `members` in `workspace.blood`. In its `package.blood` the packages have no address, and it needs no `grants`:

```blood
deps: [
    Dep { name: "iroh", caps: [.Clock, .Net, .Random] }
    Dep { name: "iroh.live", caps: [.Clock, .Fs, .Net, .Process, .Random, .Scheduler], allow_ffi: true }
    Dep { name: "bquic.native", caps: [], allow_ffi: true }
]
```

```sh
blood pkg lock
blood build two.main -o target/two
```

[CI](../.github/workflows/ci.yml) builds and tests biroh on Linux on arm64 with the same two scripts.
