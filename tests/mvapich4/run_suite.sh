#!/usr/bin/env bash
# usage: run_suite.sh [MPI_PREFIX] [LOG_DIR]
#
# Runs all MVAPICH 4.1 tests with strict pass criteria (see README.md).
# Logs go to LOG_DIR (default ./logs-YYYYmmdd-HHMMSS). Each suite builds in its
# own scratch dir, so concurrent suites don't interfere. Same environment as
# run_test.sh (SST_PREFIX, MPI_PREFIX, FAB, TIMEOUT, HOST_CC); set KEEP_WORK=1
# to keep the build dir. Exit status is the number of failed tests.
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
[ -n "$1" ] && export MPI_PREFIX=$1
L=${2:-logs-$(date +%Y%m%d-%H%M%S)}; mkdir -p "$L"
export WORK_DIR=$(mktemp -d "${TMPDIR:-/tmp}/mvapich4-suite.XXXXXX")
TESTS="sendrecv barrier bcast reduce allreduce gather allgather scatter alltoall reduce_scatter probe"
nfail=0
for t in $TESTS; do
  "$SRC/run_test.sh" $t > "$L/$t.log" 2>&1; rc=$?
  st=$(grep -o 'simulated time: .*' "$L/$t.log" | tail -1)
  if [ $rc -eq 124 ]; then r=TIMEOUT
  elif [ $rc -ne 0 ]; then r="FAIL(rc=$rc)"
  elif grep -qiE 'Abort|Assertion|expected|mismatch|error stack' "$L/$t.log"; then r=FAIL
  elif ! grep -q 'Simulation is complete' "$L/$t.log"; then r="FAIL(no-complete)"
  elif echo "$st" | grep -q '18.4467 Ms'; then r="FAIL(hang 2^64ps)"
  else r=PASS; fi
  [ "$r" = PASS ] || nfail=$((nfail+1))
  printf "%-15s %-18s %s  %s\n" $t "$r" "$st" \
    "$(grep -m1 -iE 'Abort|Assertion|expected|failed|Error:' "$L/$t.log" | cut -c1-90)"
done
[ "${KEEP_WORK:-0}" = 1 ] && echo "build dir kept: $WORK_DIR" || rm -rf "$WORK_DIR"
echo "$(( $(echo $TESTS | wc -w) - nfail )) passed, $nfail failed; logs in $L"
exit $nfail
