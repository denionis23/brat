# Contributing

## Build

Building requires `make`, a C++20 compiler (`g++` or `clang++`), and a C11
compiler (`cc`, `gcc`, or `clang`). Python 3 runs the benchmark script:

```sh
make -j4
make -j4 asan
sh scripts/smoke.sh
```

`scripts/smoke.sh` runs the examples and the programs in `lang/tests/smoke`; set `BRAT=./lang/cxx/bin/brat-cxx-asan` to run it under the sanitizers.

Formatting across all `.brat` files is checked with:

```sh
./lang/cxx/bin/brat-cxx fmt --check $(git ls-files '*.brat')
```

## Submitting changes

- Runtime, FFI, and concurrency changes must be exercised under AddressSanitizer,
  UndefinedBehaviorSanitizer, and LeakSanitizer, plus ThreadSanitizer when
  threads, locks, or channels are touched.
- Compiler and runtime edits must compile with zero warnings under `-Wall
  -Wextra -Wformat=2 -Werror` on both GCC and Clang, and `lang/engine/crt.h`
  must stay clean under `x86_64-w64-mingw32-gcc -Werror` (no bare `long` on
  Windows LLP64).
- Performance changes must include `make bench` (`python3 scripts/bench.py
  --runs 5`) numbers before and after, along with CPU model, OS, and C compiler
  version.
- A change in behaviour updates `lang/spec/SPEC.md` in the same commit.
- Keep compiled binaries, `.brat-build-*` staging directories, and scratch files
  out of commits.
