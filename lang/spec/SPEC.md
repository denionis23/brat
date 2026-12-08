# BRAT 0.7

Reference for the compiler (`lang/cxx/src/`) and C11 runtime (`lang/engine/crt/`). Where this document disagrees with the code, the code wins.

## 1. Lexical structure

Source files are UTF-8 with no NUL bytes. Comments start with `//` and run to end of line.

Identifiers match `[A-Za-z_][A-Za-z0-9_]*`.

Keywords: `break`, `catch`, `const`, `continue`, `defer`, `else`, `enum`, `export`, `extern`, `false`, `fn`, `for`, `if`, `impl`, `import`, `in`, `let`, `match`, `move`, `mut`, `or`, `pub`, `return`, `self`, `spawn`, `trait`, `true`, `try`, `unsafe`, `use`, `while`.

Contextual keywords (valid as identifiers elsewhere): `arena`, `par`, `reduce`, `scope`, `struct`.

Literals:
- Integers: decimal, `0x`, `0o`, `0b` (`_` allowed between digits). Decimals must fit signed `i64` (write `-9223372036854775808` with its minus). Hex, octal, and binary allow all 64 bits as two's complement (`0xFFFFFFFFFFFFFFFF == -1`).
- Floats: decimal with `.` or exponent (`f64`).
- Strings: `"..."` with `{expr}` interpolation. Braces that do not parse as an expression stay literal text (`"{\"a\": 1}"`). Escapes: `\n \t \r \\ \" \' \{ \}`, `\xNN` (`00`..`7f`), `\u{...}`. Unknown escapes stay verbatim (`"\d+"`). Embedded NUL is an error.

Trailing commas are allowed in calls, vectors, maps, structs, and parameter lists.

## 2. Types and bindings

| Category | Types |
|---|---|
| Scalars | `i64`, `f64`, `bool`, `str` |
| Containers | `vec[T]`, `map[K, V]` (insertion-ordered) |
| Sum / callable | `Option[T]` (`Some(T) \| None`), `Result[T, E]` (`Ok(T) \| Err(E)`), `fn(T1, ...) -> R` |
| Handles | `chan`, socket, SQLite, plugin |
| C boundary (§12) | `i8 u8 i16 u16 i32 u32 i64 u64 usize f32 f64 ptr ptr[T] slice[T] none` |

All runtime integers are signed 64-bit. `str` is valid UTF-8; `len`, indexing, and iteration operate on Unicode code points.

Type annotations are optional. Unannotated bindings and parameters have type `Dyn` and are accepted anywhere. Type checks happen at compile time only; calling an annotated function dynamically bypasses them.

- `let x = e` — immutable binding.
- `let mut x = e` — mutable binding.
- `const X = e` — top-level constant.

No implicit coercions exist where types are known (`"a" + 5`, `true + 1`, `if 1` are compile errors). On `Dyn`, `+` concatenates strings with numbers at run time.

Within a file, `fn`, `struct`, `enum`, variant, and `trait` names cannot collide with each other or with built-ins (`pub fn` may shadow a built-in for importers).

## 3. Operators and expressions

Precedence, tight to loose:
1. Postfix: `f(...)`, `a[i]`, `a.f`, `a.m(...)`, `e?`
2. Unary: `-`, `!`, `~`, `&`
3. `*`, `/`, `%`
4. `+`, `-`
5. `<<`, `>>`
6. `&`
7. `^`
8. `|`
9. `==`, `!=`, `<`, `<=`, `>`, `>=`, `in`
10. `&&`
11. `||`
12. `or`

Compound assignments: `+=`, `-=`, `*=`, `/=`, `%=`, `&=`, `|=`, `^=`, `<<=`, `>>=`. There is no `**`.

Arithmetic:
- `i64` `+`, `-`, `*`, and unary `-` wrap in two's complement.
- `i64` `/` floors toward negative infinity; `%` takes the sign of the divisor (`-7 / 2 == -4`, `-7 % 2 == 1`, `7 % -2 == -1`).
- `/` and `%` by zero raise `div by zero` (int and float). `INT64_MIN / -1` wraps to `INT64_MIN`; `INT64_MIN % -1 == 0`.
- Shifts mask the count to 6 bits (`1 << 64 == 1`); `>>` is arithmetic.
- `f64` follows IEEE 754; mixing `i64` and `f64` promotes to `f64`.
- `i64(x)` truncates toward zero (raises `integer out of range` on overflow); `f64(x)` converts to float.

Equality & indexing:
- `==` and `!=` are structural with no coercion (`1 == "1"` is `false`).
- `s * n` repeats a string. `x in v`, `sub in s`, `k in m` test membership.
- Indices must be `i64` or an integral `f64`. Out-of-bounds `v[i]` raises `index out of range`; missing `m[k]` raises `no key`.
- Map keys preserve type tags (`1`, `1.0`, `true` are distinct). Vectors, maps, structs, and closures are unhashable (`unhashable map key`).

## 4. Statements

`if` / `else`, `while`, `for`, `match`, `try` / `catch`, `defer`, `return`, `break`, `continue`, `arena`, `scope`, `spawn`, `unsafe`.

- `if` and `while` require `bool`.
- `for i in a..b` iterates `[a, b)`. `for x in coll` iterates vector items, map keys, or string code points.
- `if let Pat = e { }` and `while let Pat = e { }` bind a single pattern.
- `match` must be exhaustive for enums, `Option`, `Result`, and `bool` (or have a `_` arm). It produces a value only in `return match x { ... }`.
- `defer expr` runs LIFO on block exit (normal, `return`, `break`, `continue`, `?`, `raise`).
- `unsafe { }` marks raw pointer / FFI blocks; type and ownership checks stay active.
- Top-level `fn` cannot be declared inside a top-level `if` or loop.

## 5. Functions, generics, closures

```brat
fn area(w: i64, h: i64) -> i64 { return w * h }
fn first<T>(xs: vec[T]) -> T { return xs[0] }
let twice = fn(n) { return n * 2 }
```

- Returns are explicit (`return`). Non-void functions must return on every path.
- Default arguments: `fn f(a: i64, b: i64 = 10)`.
- Generics: inferred from call arguments (including inside `vec`, `Option`, `Result`), checked across parameters, substituted into the return type. Unconstrained `T` and bodies are erased to `Dyn`.
- Fully typed numeric/bool/typed-vec functions compile to an unboxed C fast path plus a boxed wrapper.
- Closures capture by shallow copy. They cannot reassign captures, move outer non-`Copy` bindings, or take outer `move ptr`s. Shared containers (`vec`/`map`) mutate through the reference. Top-level `let`s are module globals, not captured.
- Named functions are not first-class values (`let f = foo` is an error); pass them directly to higher-order built-ins (`map`, `filter`, `fold`, `any`, `all`, `find`, `sort_by`) or wrap them in a closure.
- Nested `fn`s do not capture enclosing locals (only their parameters and top-level bindings).

## 6. Structs, enums, traits

```brat
struct Rect { w: i64, h: i64 }
enum Shape { Box(r), Circle(radius: i64), Dot }
trait Shout { fn loud(self) -> i64 }

impl Rect {
  fn square(s: i64) { return Rect { w: s, h: s } }
  fn area(self) -> i64 { return self.w * self.h }
}
impl Shout for Rect { fn loud(self) -> i64 { return self.w * 2 } }
```

- Struct literals work with or without a `struct` declaration; declaring one fixes the schema and enables scalar replacement (SRA) of non-escaping locals at `-O2`.
- `impl` defines methods (taking `self`) and associated functions (`Rect.square(4)`). `impl Trait for T` must implement every trait method. There are no trait objects.
- Enum variant names are program-global tags; two enums may reuse a variant name only with matching arity.

## 7. Errors

Two mechanisms meet at `?`:
- Value errors: `Result[T, E]` (`Ok`/`Err`) and `Option[T]` (`Some`/`None`). `e?` unwraps `Ok`/`Some`, returns `Err`/`None` early in a `Result`/`Option` function, or raises the payload otherwise.
- Unwinding: `raise(x)` and runtime faults (OOB, div by zero, missing key, `recursion too deep`, failed `assert`) unwind to the nearest `try { } catch e { }` (binding the payload to `e`).
- Ignoring a `Result` expression as a statement (even inside `try`) is a compile error; match it, propagate with `?`, or explicitly discard with `let _ = ...`.
- Fallible lookups (`m.get`, `v.first`, `v.find`, `s.index_of`) return `value` or `None` (not `Some`). Use `is_none(x)` or `x or fallback`.
- Uncaught errors print `unhandled: Err(...)` to stderr and exit 1. Source lines are included below `-O2`, or with `--trace-lines` / `BRAT_TRACE=1` (`BRAT_TRACE=0` disables).

## 8. Ownership and borrows

Checked intra-procedurally (`borrow.cpp`, `caps.cpp`); across calls values live by reference counting. Tracks paths `x`, `x.f`, `x.f.g`, `x[i]` (all indices of `x` alias one place).

Parameter modes:
- `x: T` (`ref`, default) — shared read borrow for the call.
- `mut x: T` — exclusive mutable borrow; requires `let mut`.
- `move x: T` — consumes ownership (scalars are copied).

Rules:
- `move x` invalidates `x`; `move p.x` invalidates only `p.x` (`p.y` stays live).
- Borrows end at their last use (non-lexical).
- Branch merges are path-insensitive (`if c { move s }` marks `s` moved afterward). Returning branches do not affect post-branch state. `break` propagates moves out of the loop; moves inside `try` are visible in `catch`.
- Law of exclusivity (`E0499`): no `mut`+`mut` or `ref`+`mut`/`move` on the same root in one call or operator.
- `for x in v` borrows `v` for the loop body; mutating `v` inside is `E0502` (iterate `0..len(v)` or `v.copy()` instead).
- Returning a `ref` parameter directly (`return p` or `return p.f`) preserves alias tracking in the caller; deeper indirect returns are not tracked.
- Direct self-cycles in one function (`v.push(v)`) are rejected (`E0502`). Cross-function cycles leak (no cycle collector).

## 9. Arenas

`arena { ... }` routes all allocations in its dynamic extent (including callees) into a thread-local 64 KiB bump region freed in bulk on exit (up to 4 chunks / 256 KiB cached per thread; poisoned under ASan).

- `own(x)` deep-copies an arena value onto the RC heap (no-op for scalars, inline strings <= 14 B, and heap values; max depth 2000).
- The checker rejects storing an arena value in an outer binding, sending it over a channel, or passing it to `spawn`, `par for`, `ptr_write_*`, or `slice_set` without `own(...)`.
- Values allocated inside a called function and stored into an outer heap object/global/channel/`raise` are deep-copied to the heap automatically at the store.

## 10. Concurrency

- `spawn { ... }` runs on the thread pool (shallow-copies bindings, shares underlying containers). `scope { ... }` joins all tasks spawned inside it and re-raises the first uncaught error. `join(h)` and `join_all()` also synchronize.
- Data-race check (`B0522`): between `spawn` and join, any binding written by a task (including via C `writes(p)`, `&x`, `ptr_write_*`, `slice_set`, known callees, and `let`-bound closures) cannot be read or written by the parent or siblings.
- `chan(cap)`: bounded MPMC queue (`1 <= cap <= 1,048,576`). `send(x)` blocks when full and raises when closed; `recv()` returns `None` when closed and empty; `close()` closes. Failure in a `scope` cancels peer channel waits and re-raises the first failure.
- Pool sizing: `BRAT_THREADS` workers (default hardware threads, max 32); expands on blocked waits up to 4096 threads. No green threads or async runtime.
- `par for x in xs reduce(op, unit) { body }`: parallel chunked map-reduce folded in index order `0..len(xs)`. `op` and `body` must be pure (empty inferred effect row: no `raise`, `io`, `alloc`, `spawn`, `ffi`, or outer writes).

## 11. Modules and packages

Every `.brat` file is a module. Top-level items are private unless marked `pub`.

- `import a.b` exposes `b.foo` (and unqualified `foo` if unambiguous). `pub use other.x` re-exports.
- Search order: relative to importer (`a/b.brat`), `vendor/` (near entry or `brat.lock`), `lang/std` (`$BRAT_STDLIB`) for `std.*`.
- Loaded once, flattened, and dead-function-pruned before emission. Top-level code runs at first import; cycles with two+ stateful modules are refused.
- A sibling `.bri` file pins the public interface (missing/mismatched exports fail loading). `brat api --diff a.bri b.bri` classifies changes as `none`, `minor`, or `major`.
- Packages (`brat pkg`) are `.tar.gz` archives (max 16 MiB) vendored into `vendor/` and pinned by SHA-256 in `brat.lock`. Supports local paths, HTTPS URLs, `github.com/owner/repo@ref`, or a static JSON index (`$BRAT_INDEX`). Transactional swap with rollback; rejects path traversal, links, cycles, >64 packages, and internal IPs (unless `BRAT_PKG_ALLOW_INTERNAL=1`). Packages with `c_sources`/`c_headers` in `brat.pkg.json` compile and generate `.bratbind` manifests automatically.

## 12. C interop and plugins

```brat
extern fn puts(s: str) -> i32
extern "libm.so.6" { extern fn sin(x: f64) -> f64 }
extern struct Point { x: i64, y: f64 }
extern packed struct WireHdr { kind: u8, len: i32 }
extern union Payload { iv: i64, fv: f64 }
```

Calling `extern fn` requires verification against `--header`, `--object`, or a `.bratbind` manifest (bypass with `--unsafe-ffi`).

- Types: `i8..u64`, `usize`, `f32`, `f64`, `bool`, `str` (`const char *`), `ptr` (`void *`), `ptr[T]` (`T *`), `extern struct`/`union`, `fn(...) -> T`, `none`, variadics (`..ptr`, `..i64`, `..f64`, `..Struct`). Narrow ints are range-checked in and extended out (`u64`/`usize` > `INT64_MAX` raises).
- Verification: checks arity, variadics, `const char *`, callback signatures, and DWARF v2–v5 / symbol tables on `.o/.a/.so/.dylib/.dll`. Emits `_Static_assert` on struct size and field offsets, and embeds a `BRATFFI1` section in built binaries (`brat ffi --header h --bin ./prog`). Raw `#ifdef` needs `--preprocess`.
- Ownership & out-params: `-> move ptr` (must be freed or returned on every path), `move p: ptr`, `-> ptr borrows(p)`. `&x` at `ptr[T]` passes a `T`-sized out-slot (`x` must be `let mut`, no aliasing `&x, &x`).
- Strings: `str` args pass `const char *`; `str` returns copy and validate UTF-8 (`NULL` raises). `str_from_ptr(p, n)`, `ptr_of_str(s)`. Inline strings (<=14 B) and returned C strings are pinned in a pool capped by `BRAT_PIN_BUDGET_BYTES` (default 64 MiB).
- Slices & structs: `slice_of_ptr(p, len, "u8"|"i32"|"i64"|"f32"|"f64")`, `slice_of_struct`, `slice_get`, `slice_set`, `ptr_read_*`, `ptr_write_*`, `p[i]` on `ptr[T]`.
- Annotations after return type: `errno` (turns `NULL`/`-1` into catchable error), `reads(p)`, `writes(p)`, `pure`, `nothrow`. Callbacks take `thread(same|any)` and `reenter(yes|no)`.
- Dynamic libraries: `export fn` + `brat build --shared` exports C ABI (`brat_plugin_abi_v1`). Runtime loading: `lib_open(path)`, `lib_sym(h, name)`, `call(sym, "i64(i64,i64)", ...)`, `lib_close(h)` (waits for in-flight calls; use after close is `B0530`).

## 13. Built-ins and methods

Globals (no import):
- I/O & formatting: `print(...)`, `eprint(...)`, `str(x)`, `len(x)`
- Conversions: `i64(x)`, `f64(x)`, `chr(n)`, `ord(s)`
- Control & errors: `assert(c[, msg])`, `raise(x)`, `exit(code)`, `unwrap(x)`, `unwrap_or(x, d)`
- Predicates: `is_ok`, `is_err`, `is_some`, `is_none`, `is_int`, `is_float`, `is_str`, `is_bool`, `is_vec`, `is_map`
- Memory & concurrency: `own(x)`, `chan(cap)`, `join(h)`, `join_all()`, `sleep_ms(ms)`
- System: `args()`, `args_bytes()`, `time_ms()`, `mono_ns()`, `env_get(k)`, `env_get_bytes(k)`, `read_file`, `write_file`, `append_file`, `sql_open`, `proc_run`
- Regex (Pike VM, linear time, ECMAScript subset, max 64 groups / 1024 repeat / 65536 ops; no lookaround or backrefs): `re_match(t, p)`, `re_find`, `re_captures`, `re_replace(t, p, r)`

Methods:
- `str` (immutable, code-point indexed): `split([sep])`, `split_once(sep)`, `lines()`, `chars()`, `trim()`, `lower()`, `upper()`, `starts_with`, `ends_with`, `contains`, `index_of`, `replace`, `repeat`, `slice(a, b)`, `parse_int()`, `parse_float()`, `copy()`.
- `vec`: `push`, `pop`, `ins`, `del`, `swap`, `first`, `last`, `slice`, `rev`, `copy`, `sort`, `sort_by`, `join`, `sum`, `min`, `max`, `pos`, `enumerate`, `zip`, `chunks`, `map`, `filter`, `any`, `all`, `find`, `fold`.
- `map`: `get`, `get_or`, `has`, `set`, `del`, `keys`, `vals`, `items`, `copy`.
- `Option`/`Result`: `unwrap`, `unwrap_or`, `is_ok`, `is_err`, `is_some`, `is_none`.
- `chan`: `send`, `recv`, `close`.

## 14. Standard library

Twelve modules in `lang/std/` with `.bri` contracts. Fallible calls return `Result`. File and SQLite paths are confined to the program directory (`O_NOFOLLOW`) unless `BRAT_FILES=1`.

- `std.json`: `parse` (RFC 8259, C, max depth 2000), `stringify`, `stringify_indent`, `get_path`, `get_str`, `get_int`, `get_bool`.
- `std.http`: HTTP/1.1 & HTTPS client (`get`, `get_ca`, `get_follow`, `post_json`, `request`, `request_ex`, `request_headers`, `request_tls_ca`, `*_keep_alive`), server (`listen`, `accept_request`, `serve_once`, `serve_keep_alive`, `read_request`, `respond*`), URL/query helpers.
- `std.sqlite`: `open`, `open_memory`, `close`, `exec`, `query`, `query_one`, `scalar_int` (parameterized; blocks `ATTACH`, `VACUUM INTO`, `load_extension`, escaping `PRAGMA`s).
- `std.crypto`: `sha256`, `sha256_hex`, `hmac_sha256`, `hmac_sha256_hex`, `constant_time_eq`, `rand_bytes`, `rand_hex`.
- `std.fs`: `exists`, `is_file`, `is_dir`, `file_size`, `mkdir_all`, `list_dir`, `rename`, `remove`, `remove_dir`, `read_or`, `read_lines`, `write_lines`, `append_text`, `write_atomic`, `open_read`, `read_line`, `close`, `stdin_line`.
- `std.path`: `is_abs`, `join`, `dir`, `base`, `ext`, `stem`, `with_ext`, `norm`, `rel`.
- `std.bytes`: `read`, `write`, `from_str`, `to_str`, `eq`, `starts_with`, `concat`, `slice`, `index_of`, `to_hex`, `from_hex`, `to_base64`, `from_base64`.
- `std.cli`: `has_flag`, `opt`, `opt_int`, `positional`, `subcommand`, `subcommand_args`.
- `std.csv`: RFC 4180 `parse`, `dump`.
- `std.time`: `now_ms`, `now_mono_ns`, `unix_sec`, `sleep`, civil calendar math, `format_iso8601_utc`, `parse_iso8601_utc`, `format_duration_ms`.
- `std.env`: `get`, `get_bytes`, `get_or`, `has`, `flag` (filters names containing `SECRET`, `KEY`, `TOKEN`, `PASS`, `PASSWORD`, `CREDENTIAL`, `PRIVATE`; use `BRAT_ENV_ALLOW` for strict allowlisting).
- `std.proc`: `run`, `run_timeout`, `status`, `output` (`execve`, no shell, disabled unless `BRAT_EXEC=1` or `BRAT_EXEC_ALLOW`; 16 MiB output cap).

## 15. CLI and environment

`make` builds `lang/cxx/bin/brat-cxx` and symlinks `bin/brat`.

| Command | Purpose |
|---|---|
| `brat --version` | print version (`0.7.0`) |
| `brat check [--json] FILE...` | parse, resolve imports, check types and ownership |
| `brat run [-O0\|-O1\|-O2] [-g] [--trace-lines] [--mem N] FILE [-- args]` | check, compile (cached), run |
| `brat build [-O..] [-g] [--static\|--dynamic] [--shared] [--link F] [--target T] [--trace-lines] [--mem N] [--header H] FILE -o OUT` | build executable or shared library (`-g` emits `#line` / DWARF) |
| `brat dist [--target T[,T]] [--shared] FILE [-o DIR]` | cross-build per target triple |
| `brat emit-c [-O..] [-g] [--bundle] [--no-check] [--trace-lines] FILE [-o OUT]` | emit C11 |
| `brat ffi [--json] [--preprocess] [-I d] [-D K=V] [--target T] [--abi-matrix] [--header H] [--object O] [--bin B] FILE` | verify `extern` declarations |
| `brat bindgen <H \| RS> [--lang brat\|python\|go\|rust] [--lib L] [--preprocess] [--header-only] [--inline-arrays] [-I d] [-D K=V] [--target T] [-o OUT]` | generate bindings + `.bratbind` |
| `brat fmt [--check\|--stdout] FILE...` | format sources |
| `brat test [-j N] [--filter S] PATH...` | run `test_*.brat` in parallel |
| `brat pkg add\|install\|update\|verify\|list\|remove\|publish ...` | manage vendored packages |
| `brat deps [--dot\|--json] [-o OUT] FILE` | import graph |
| `brat api [--json] FILE` / `brat api --diff A.bri B.bri` | module interface and compatibility diff |
| `brat doc [--json] [-o OUT] PATH` | API docs |
| `brat new NAME [--kind service\|tool]` | scaffold project |
| `brat bundle DIR` | self-contained toolchain bundle |
| `brat explain [--json] [CODE]` | diagnostic explanation and example |
| `brat mcp` | MCP stdio server |

Environment variables: `BRAT_CC` (default `cc`), `BRAT_CC_TIMEOUT_MS` (default `120000`), `BRAT_CACHE`, `BRAT_NATIVE_CACHE_DISABLE=1`, `BRAT_NO_PCH=1`, `BRAT_STDLIB`, `BRAT_INDEX`, `BRAT_PKG_ALLOW_INTERNAL=1`, `BRAT_CASE_MAP_VERSION` (`1500`|`1600`), `BRAT_MOVE_RT=0`, `BRAT_FILES=1`, `BRAT_EXEC=1`, `BRAT_EXEC_ALLOW`, `BRAT_PROC_TIMEOUT_MS`, `BRAT_ENV_ALLOW`, `BRAT_ENV_DENY_ALL=1`, `BRAT_RECURSION_BUDGET` (`1..1000000`, default `2000`), `BRAT_PIN_BUDGET_BYTES` (default `64 MiB`), `BRAT_THREADS` (max `32`), `BRAT_TRACE` (`0`|`1`).

## 16. Diagnostics, limits, implementation

Diagnostics (`brat check --json`, `brat explain CODE`):
- Ownership / borrows: `E0382` (use after move), `E0499` (exclusivity), `E0502` (mutate while iterating / self-cycle), `E0505` (move while borrowed), `E0507` (move borrowed param), `E0515` (borrow/arena escape), `E0596` (mutate immutable).
- Concurrency & plugins: `B0521` (borrow escapes `spawn`), `B0522` (data race), `B0530` (use after `lib_close`), `B0531` (plugin signature mismatch).
- General & warnings: `B0101` (undeclared), `B0000` (other check error), `P0001` (syntax / non-exhaustive `match`), `T0001` (type / arity / arena escape), `F0001` (FFI error), `W0001` (unused var), `W0002` (unused `mut`), `W0003` (unused `import`), `W0004` (cut-short interpolation).

Limits:
- Call depth: `2000` frames + `256 KiB` stack guard (raises `recursion too deep`). Deep value walks (`print`, `==`, `<`, `own`, `json.parse`): `2000` levels.
- Parser nesting: `200` levels (blocks/parens/patterns/types), `1000` expression tree height.
- Value layout: 16-byte `Val` (1-byte tag, 1-bit `imm` flag for single-bit RC skip on primitives, inline SSO up to 14 UTF-8 bytes or 8-byte payload/RC pointer). Non-atomic RC until threads or plugins enable `BRAT_CRT_MT`.

Pipeline (`lang/cxx/src/`, C++20, zero external dependencies):
`lexer.cpp` → `parser.cpp` → `module.cpp`/`driver_pkg.cpp` → `check.cpp` → `borrow.cpp`/`caps.cpp`/`capability.cpp`/`parfor.cpp` → `ffi_cdecl.cpp`/`ffi_object.cpp` → `ssa.cpp` → `domain.h`/`ir.cpp` (interval/congruence/zone analysis for `-O1`/`-O2` check elision) → `emit.cpp` (two-pass C11 emission with `BRAT_CRT_MASK` subsystem pruning) → C11 compiler + `lang/engine/crt/{core,ops_str,conc,sql_proc,net_tls}.h`.

Benchmarks (`make bench`, median of 5, AMD EPYC 7763, GCC 13.3 `-O2`, CPython 3.14.2):

| Workload | C `-O2` | BRAT `-O2` | CPython |
|---|---:|---:|---:|
| `fib(35)` | 0.026 s | 0.052 s | 1.273 s |
| `int_loop(100M)` | 0.127 s | 0.126 s | — |
| `vec3_sra(50M)` | 0.134 s | 0.134 s | — |
| `str_append(200k)` | 0.014 s | 0.028 s | 0.059 s |
| `dyn_records(100k)` | — | 0.021 s | 0.050 s |
| `json_roundtrip(5k)` | — | 0.008 s | 0.070 s |

Compile-time scaling (`brat build -O2`, cold cache): 50 / 100 / 200 / 400 heap-string locals → 18.5 / 28.9 / 50.0 / 92.2 KB C in 1.90 / 2.07 / 2.57 / 3.47 s.

Platforms: Linux x86-64 (GCC, Clang, ASan/UBSan/LSan), macOS arm64, Windows x86-64 (MinGW-w64). Big-endian and 32-bit Windows are unsupported.

Non-goals / known limits: no lifetime annotations, no cycle collector, no green threads or async runtime, no trait objects, no macros, no deadlock detector; closures stored in struct fields hide writes from `B0522`; C code violating its `extern` contract is unchecked; confinement (`BRAT_FILES`, env filter, `BRAT_EXEC`) is guardrails, not a hostile-code sandbox.
