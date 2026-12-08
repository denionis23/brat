# Examples

Run from the repository root after `make -j4`: `./bin/brat run examples/NAME.brat`.

| File | Shows |
|---|---|
| `hello.brat` | the smallest program |
| `word_count.brat` | maps, string methods, `sort_by` |
| `shapes.brat` | `struct`, `enum`, `trait`, `impl`, `match` |
| `errors.brat` | `Result`, `?`, `try`/`catch`, `defer` |
| `closures.brat` | closures that keep state, `map`, `filter`, `fold` |
| `ownership.brat` | `mut` and `move` parameters |
| `workers.brat` | `scope`, `spawn`, channels |
| `parallel_sum.brat` | `par for ... reduce(...)` |
| `json_arena.brat` | `std.json` and `arena` |
| `sqlite_kv.brat` | `std.sqlite` with `defer` cleanup |
| `c_ffi_math.brat` | C calls checked against `c_ffi_math.h`: `--header examples/c_ffi_math.h` |
| `sqlite_ffi.brat` | typed pointers and prepared statements over `libsqlite3` |
| `code_stats.brat` | a command-line line counter: `-- .` |
