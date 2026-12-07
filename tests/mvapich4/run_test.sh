#!/usr/bin/env bash
# usage: run_test.sh TEST [MPI_PREFIX]        e.g. run_test.sh sendrecv
#
# Builds libtest_mv2_TEST.so against MVAPICH 4.1 with `hgcc --mpi=mvapich2`
# and runs it under SST/Mercury over the Iris sumi ("sstmac") libfabric provider.
#
# Environment:
#   SST_PREFIX  SST core/elements/hgcc install prefix  (default: dirname of `which sst`/..)
#   MPI_PREFIX  MVAPICH 4.1 install (or 2nd argument)  (default $SST_PREFIX/mvapich-4.1)
#   FAB         dir holding the sumi libfabric         (default $SST_PREFIX/lib/sst-elements-library/ext)
#               It must be on LD_LIBRARY_PATH *and* SST_LIB_PATH, else MPI receives
#               never complete and the simulated time reads 18.4467 Ms (2^64 ps).
#   WORK_DIR    build/scratch dir for hgcc output      (default: a fresh mktemp -d)
#   TIMEOUT     wall-clock limit in seconds            (default 300)
#   HOST_CC     compiler for the tiny host-side shim   (default cc)
set -e
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
[ -n "$1" ] || { sed -n '2,3p' "$0"; exit 2; }
T=test_mv2_$1
[ -f "$SRC/$T.c" ] || { echo "Error: no such test: $SRC/$T.c"; exit 2; }

if [ -z "$SST_PREFIX" ]; then
  _sst=$(command -v sst) || { echo "Error: sst not on PATH; set SST_PREFIX."; exit 1; }
  SST_PREFIX="$(cd "$(dirname "$_sst")/.." && pwd)"
fi
P=$SST_PREFIX
MPI=${2:-${MPI_PREFIX:-$P/mvapich-4.1}}
E=$P/lib/sst-elements-library
FAB=${FAB:-$E/ext}
for f in "$P/bin/hgcc" "$P/bin/sst" "$MPI/lib/libmpi_nopmi.a" "$FAB/libfabric.so"; do
  [ -e "$f" ] || { echo "Error: $f not found (check SST_PREFIX / MPI_PREFIX / FAB)."; exit 1; }
done

WORK=${WORK_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/mvapich4-test.XXXXXX")}
mkdir -p "$WORK"; WORK="$(cd "$WORK" && pwd)"
echo "work dir: $WORK"

export PATH=$P/bin:$PATH SST_HG_PREFIX=$P FI_PROVIDER=sstmac
export SST_LIB_PATH="$WORK:$FAB:$E/ext" PYTHONPATH="$SRC${PYTHONPATH:+:$PYTHONPATH}"
export LD_LIBRARY_PATH="$FAB:$E:$P/lib:$E/ext:$WORK${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

cd "$WORK"   # hgcc writes its intermediate files to the current directory
[ -f hgcc_stdio_compat.o ] || ${HOST_CC:-cc} -fPIC -c "$SRC/hgcc_stdio_compat.c" -o hgcc_stdio_compat.o
hgcc --mpi=mvapich2 --mpi-prefix="$MPI" --app-name="$T" -std=gnu11 -fPIC \
     "$SRC/$T.c" hgcc_stdio_compat.o -o "lib$T.so"
rm -f register_app_gen.*.o mv2_mpi_wrappers.o mv2_ld_glibc_stub.o
timeout "${TIMEOUT:-300}" sst "$SRC/run_$T.py"
