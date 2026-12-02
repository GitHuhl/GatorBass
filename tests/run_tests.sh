#!/usr/bin/env bash
# Runs every test program, then compares their "hash" lines against tests/golden.txt.
#   tests/run_tests.sh <builddir> <gatorbass> <gatorbass.clap>           check
#   tests/run_tests.sh --update <builddir> <gatorbass> <gatorbass.clap>  rewrite tests/golden.txt
set -u
update=0
if [ "${1:-}" = "--update" ]; then update=1; shift; fi
bindir=$1; app=$2; plugin=$3
here=$(cd "$(dirname "$0")" && pwd)
golden="$here/golden.txt"
out=$(mktemp -d); results="$out/results.txt"; : > "$results"
failed=0
run() { # name, command...
    local name=$1; shift
    echo "== $name"
    if ! "$@" > "$out/$name.log" 2>&1; then failed=1; fi
    grep -E '^(ok|FAIL) ' "$out/$name.log" | sed 's/^/   /'
    grep -E '^hash ' "$out/$name.log" >> "$results"
    grep -q '^FAIL' "$out/$name.log" && failed=1
}
run string "$bindir/test_string"
run instrument "$bindir/test_instrument"
run clap "$bindir/test_clap" "$plugin"
run standalone bash "$here/test_standalone.sh" "$app" "$out"

if [ $update = 1 ]; then
    { echo "# Expected fingerprints for tests/run_tests.sh. Regenerate with 'make test-golden' after an"
      echo "# intended change to the sound."
      sed 's/^hash //' "$results" | sort; } > "$golden"
    echo "== golden: wrote $(grep -vc '^#' "$golden") fingerprints to tests/golden.txt"
else
    echo "== golden"
    mismatches=0
    while read -r _ name value; do
        expected=$(awk -v n="$name" '$1 == n { print $2 }' "$golden" 2>/dev/null)
        if [ -z "$expected" ]; then echo "   NEW  $name (not in tests/golden.txt -- run 'make test-golden')"; mismatches=$((mismatches+1))
        elif [ "$expected" != "$value" ]; then echo "   DIFF $name: expected $expected, got $value"; mismatches=$((mismatches+1)); fi
    done < "$results"
    total=$(wc -l < "$results")
    if [ $mismatches = 0 ]; then echo "   ok   all $total fingerprints match"; else echo "   $mismatches of $total fingerprints differ"; failed=1; fi
fi
rm -rf "$out"
if [ $failed = 0 ]; then echo PASS; else echo FAILED; exit 1; fi
