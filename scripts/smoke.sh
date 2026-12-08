#!/bin/sh
set -u
bin=${BRAT:-./bin/brat}
status=0

run() {
  "$bin" run "$1" >/dev/null 2>&1 </dev/null && got=0 || got=$?
  [ "$got" -eq "$2" ] || { echo "FAIL $1: exit $got, want $2"; status=1; }
}

for f in examples/*.brat; do
  case "${f##*/}" in
    c_ffi_math.brat|sqlite_ffi.brat) ;;
    *) run "$f" 0 ;;
  esac
done

for f in lang/tests/smoke/*.brat; do
  case "${f##*/}" in
    generic_bad.brat|plugin_refused.brat|own_bad.brat|own_break_bad.brat|own_move.brat|own_paths_bad.brat|own_priv.brat|own_sig.brat|spawn_closure_bad.brat) run "$f" 1 ;;
    proc.brat) ;;
    *) run "$f" 0 ;;
  esac
done

"$bin" fmt --check examples/*.brat lang/std/*.brat >/dev/null 2>&1 </dev/null ||
  { echo "FAIL fmt --check"; status=1; }
"$bin" explain B0522 2>/dev/null </dev/null | grep -q "data race" ||
  { echo "FAIL explain B0522"; status=1; }

tmp=$(mktemp -d)
{ "$bin" bindgen lang/tests/ffi/mini.h -o "$tmp/bind.brat" &&
  "$bin" ffi "$tmp/bind.brat" --header lang/tests/ffi/mini.h; } >/dev/null 2>&1 </dev/null ||
  { echo "FAIL bindgen/ffi round trip"; status=1; }
sed 's/k: i32/k: i64/' "$tmp/bind.brat" > "$tmp/bad.brat"
"$bin" ffi "$tmp/bad.brat" --header lang/tests/ffi/mini.h >/dev/null 2>&1 </dev/null &&
  { echo "FAIL ffi accepted a mismatched signature"; status=1; }
"$bin" test --filter pass lang/tests/testrun >/dev/null 2>&1 </dev/null ||
  { echo "FAIL brat test on a passing test"; status=1; }
"$bin" test lang/tests/testrun >/dev/null 2>&1 </dev/null &&
  { echo "FAIL brat test ignored a failing test"; status=1; }
rm -rf "$tmp"

deep=$(mktemp)
for tail in '+1' ' < 1' '.b' '[0]' '?'; do
  awk -v t="$tail" 'BEGIN { printf "let x = a"; for (i = 0; i < 200000; i++) printf "%s", t; print "" }' > "$deep"
  "$bin" check "$deep" 2>&1 </dev/null | grep -q "too deep" || { echo "FAIL deep chain '$tail'"; status=1; }
done
awk 'BEGIN { print "fn f() {"; for (i = 0; i < 40; i++) print "for i" i " in 0..2 {"; print "print(1)"; for (i = 0; i < 40; i++) print "}"; print "}" }' > "$deep"
( ulimit -t 30; "$bin" check "$deep" >/dev/null 2>&1 </dev/null ) || { echo "FAIL nested loops compile time"; status=1; }
awk 'BEGIN { for (i = 0; i < 8000; i++) printf "fn g%d(n: i64) -> i64 {\n  return n + %d%s\n}\n", i, i, i ? sprintf(" + g%d(n)", i - 1) : ""; print "print(g7999(1))" }' > "$deep"
( ulimit -t 20; "$bin" emit-c "$deep" -o "$deep.c" >/dev/null 2>&1 </dev/null ) || { echo "FAIL call chain compile time"; status=1; }
rm -f "$deep" "$deep.c"

for level in -O1 -O2; do
  "$bin" run "$level" lang/tests/smoke/ssa_opt.brat >/dev/null 2>&1 </dev/null ||
    { echo "FAIL lang/tests/smoke/ssa_opt.brat $level"; status=1; }
done

env BRAT_EXEC=1 BRAT_EXEC_ALLOW=/bin/echo,/usr/bin/env SMOKE_SECRET_TOKEN=hidden SMOKE_VISIBLE=shown \
  "$bin" run lang/tests/smoke/proc.brat >/dev/null 2>&1 </dev/null || { echo "FAIL lang/tests/smoke/proc.brat"; status=1; }

exit "$status"
