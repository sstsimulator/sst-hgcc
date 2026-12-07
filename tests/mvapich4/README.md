# MVAPICH 4.1 under SST/Mercury — test suite

Small MPI programs compiled with `hgcc --mpi=mvapich2` and run as SST/Mercury
apps over the Iris sumi ("sstmac") libfabric provider. Each test checks its
own results and calls `MPI_Abort` on any mismatch; rank 0 prints `PASS: ...`.

| Test | Ranks | Checks |
|---|---|---|
| sendrecv | 2 | point-to-point `MPI_Send`/`MPI_Recv` |
| barrier, bcast, reduce, allreduce, gather, allgather, scatter, alltoall, reduce_scatter | 8 | collective results, element by element |
| probe | 2 | `Iprobe` miss (FI_ENOMSG), `Probe`+`Recv` (FI_PEEK), `Iprobe` ANY/ANY, `Mprobe`/`Mrecv` (FI_CLAIM; claimed message not stolen), truncation (FI_ETRUNC → `MPI_ERR_TRUNCATE`), comm-free drain of an unmatched message (MPICH ≥ 4 only) |

The older MVAPICH2 2.3.x tests are in `../mv2`.

## Requirements

- SST core, sst-elements and sst-hgcc, installed under one prefix (`$SST_PREFIX`).
  sst-elements must include the sumi libfabric fixes for MVAPICH 4 (merged in
  sstsimulator/sst-elements#2744), and sst-hgcc must initialize C function-local
  statics only once (otherwise MVAPICH 4.1 misbehaves at `MPI_Init`).
- MVAPICH 4.1 built for SST with the patches in `mvapich-patches/` (below).

## Building MVAPICH 4.1 for SST

MVAPICH 4.1 (MPICH 4.3, ch4:ofi) needs four patches, applied with `git am`
to the unmodified 4.1 release tarball:

1. `0001` source portability fixes for hgcc
2. `0002` skip process-global side effects when ranks share a process
3. `0003` ch4/ofi: support the SST "sstmac" provider (capability preset, CQ/AV/counter fallbacks)
4. `0004` adds `build_linux_sst.sh`, which configures (`--with-device=ch4:ofi`,
   `--enable-nolocal`, external Iris PMI), builds and installs MVAPICH with
   hgcc and produces the `libmpi_nopmi.a` that `hgcc --mpi=mvapich2` links.

```sh
# unpack mvapich-4.1.tar.gz, then:
cd mvapich-4.1
git init -q && git add -A && git commit -qm "MVAPICH 4.1"
git am /path/to/sst-hgcc/tests/mvapich4/mvapich-patches/*.patch
./build_linux_sst.sh $SST_PREFIX ../build-mvapich-4.1      # installs to $SST_PREFIX/mvapich-4.1
```

Re-make only with `SKIP_CONFIGURE=1 ./build_linux_sst.sh ...`. hgcc does not
track header dependencies: after editing any MVAPICH header, `make clean` in
the build dir first.

## Running

    ./run_test.sh sendrecv [MPI_PREFIX]       # one test
    ./run_suite.sh [MPI_PREFIX] [LOG_DIR]     # all 11; exit status = number of failures

Environment: `SST_PREFIX` (default: the prefix of `sst` on `PATH`),
`MPI_PREFIX` (default `$SST_PREFIX/mvapich-4.1`), `FAB` (sumi libfabric dir,
default `$SST_PREFIX/lib/sst-elements-library/ext`), `TIMEOUT` (seconds per
test, default 300), `WORK_DIR` (build dir for `run_test.sh`, default a fresh
temp dir), `KEEP_WORK=1` (keep the suite's build dir), `HOST_CC` (default `cc`).

`run_suite.sh` reports PASS only if the run exits 0, prints
`Simulation is complete`, no log line matches
`Abort|Assertion|expected|mismatch|error stack`, and the simulated time is
not `18.4467 Ms` (2^64 ps — the signature of a receive that never completed,
e.g. when `$FAB` is missing from `SST_LIB_PATH` or `LD_LIBRARY_PATH`).
Passing tests therefore must not print those words.

Expected simulated times (platform in `platform_file_mv2_test.py`):

| Test | Simulated time |
|---|---|
| sendrecv | 2.21447 us |
| barrier | 7.97035 us |
| bcast, reduce, allreduce, gather, allgather, reduce_scatter | 6.64135 us |
| scatter, alltoall | 7.91535 us |
| probe | 8.98047 us |

## Caveats

- About 1 in 30 runs segfaults in `MPI_Init` (`MPIR_get_supported_memory_kinds`)
  with no output. This is a suspected hgcc bug with statically-initialized
  pointer tables, not a test failure as such. Re-run to confirm.
- `MPI_Cancel` of a receive is not tested: sumi does not yet return
  `FI_ECANCELED`, so it would spin forever.
- `hgcc_stdio_compat.c` shims `setenv`/`putenv`, which libhg doesn't provide.
