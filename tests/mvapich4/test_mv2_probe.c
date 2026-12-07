/* Two-rank probe / truncation / comm-free-drain test under SST.
 * Exercises the sumi libfabric provider's FI_PEEK, FI_PEEK|FI_CLAIM,
 * FI_ENOMSG and FI_ETRUNC CQ error paths through MPICH ch4:ofi. */
#define ssthg_app_name test_mv2_probe
#include <mpi.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static int rank = -1;

#define FAIL(...) do { \
    fprintf(stderr, "test_mv2_probe: rank %d FAILED: ", rank); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); \
    MPI_Abort(MPI_COMM_WORLD, 2); } while (0)

static void check_status(const MPI_Status* st, int src, int tag, int count, const char* what)
{
  int n = -1;
  MPI_Get_count(st, MPI_INT, &n);
  if (st->MPI_SOURCE != src || st->MPI_TAG != tag || n != count)
    FAIL("%s: status src=%d tag=%d count=%d, expected %d/%d/%d",
         what, st->MPI_SOURCE, st->MPI_TAG, n, src, tag, count);
}

int main(int argc, char** argv) {
  MPI_Init(&argc, &argv);
  int size = -1;
  MPI_Comm_rank(MPI_COMM_WORLD, &rank);
  MPI_Comm_size(MPI_COMM_WORLD, &size);
  if (size != 2) {
    if (rank == 0) fprintf(stderr, "test_mv2_probe: need exactly 2 ranks (got %d)\n", size);
    MPI_Abort(MPI_COMM_WORLD, 1);
  }
  MPI_Status st;
  int flag, buf[8];

  /* 1. Iprobe with nothing sent on this tag: FI_PEEK -> FI_ENOMSG */
  MPI_Iprobe(MPI_ANY_SOURCE, 99, MPI_COMM_WORLD, &flag, &st);
  if (flag) FAIL("iprobe on unused tag 99 found a message");
  MPI_Barrier(MPI_COMM_WORLD);
  fprintf(stderr, "[test_mv2_probe] rank %d: 1 iprobe-empty ok\n", rank);

  /* 2. Blocking Probe, then Recv (FI_PEEK hit, message stays queued) */
  if (rank == 0) {
    int s[3] = {10, 11, 12};
    MPI_Send(s, 3, MPI_INT, 1, 1, MPI_COMM_WORLD);
  } else {
    MPI_Probe(0, 1, MPI_COMM_WORLD, &st);
    check_status(&st, 0, 1, 3, "probe");
    MPI_Recv(buf, 3, MPI_INT, 0, 1, MPI_COMM_WORLD, &st);
    check_status(&st, 0, 1, 3, "recv after probe");
    if (buf[0] != 10 || buf[1] != 11 || buf[2] != 12) FAIL("recv after probe: bad data");
  }
  MPI_Barrier(MPI_COMM_WORLD);
  fprintf(stderr, "[test_mv2_probe] rank %d: 2 probe+recv ok\n", rank);

  /* 3. Iprobe loop with ANY_SOURCE/ANY_TAG */
  if (rank == 0) {
    int v = 77;
    MPI_Send(&v, 1, MPI_INT, 1, 5, MPI_COMM_WORLD);
  } else {
    flag = 0;
    while (!flag) MPI_Iprobe(MPI_ANY_SOURCE, MPI_ANY_TAG, MPI_COMM_WORLD, &flag, &st);
    check_status(&st, 0, 5, 1, "iprobe any/any");
    MPI_Recv(buf, 1, MPI_INT, st.MPI_SOURCE, st.MPI_TAG, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    if (buf[0] != 77) FAIL("recv after iprobe: got %d", buf[0]);
  }
  MPI_Barrier(MPI_COMM_WORLD);
  fprintf(stderr, "[test_mv2_probe] rank %d: 3 iprobe-any ok\n", rank);

  /* 4. Mprobe/Mrecv (FI_PEEK|FI_CLAIM then FI_CLAIM recv). A second message
   *    with the same tag must not be stolen by the claimed one. */
  if (rank == 0) {
    int a[2] = {1, 2}, b[2] = {3, 4};
    MPI_Send(a, 2, MPI_INT, 1, 2, MPI_COMM_WORLD);
    MPI_Send(b, 2, MPI_INT, 1, 2, MPI_COMM_WORLD);
  } else {
    MPI_Message m;
    MPI_Mprobe(0, 2, MPI_COMM_WORLD, &m, &st);
    check_status(&st, 0, 2, 2, "mprobe");
    MPI_Recv(buf, 2, MPI_INT, 0, 2, MPI_COMM_WORLD, &st); /* gets the 2nd message */
    if (buf[0] != 3 || buf[1] != 4) FAIL("recv while 1st message claimed: got %d,%d", buf[0], buf[1]);
    MPI_Mrecv(buf, 2, MPI_INT, &m, &st);
    check_status(&st, 0, 2, 2, "mrecv");
    if (buf[0] != 1 || buf[1] != 2) FAIL("mrecv: got %d,%d", buf[0], buf[1]);
  }
  MPI_Barrier(MPI_COMM_WORLD);
  fprintf(stderr, "[test_mv2_probe] rank %d: 4 mprobe/mrecv ok\n", rank);

  /* 5. Truncation: FI_ETRUNC error completion -> MPI_ERR_TRUNCATE, partial data */
  MPI_Comm_set_errhandler(MPI_COMM_WORLD, MPI_ERRORS_RETURN);
  if (rank == 0) {
    int s[4] = {20, 21, 22, 23};
    MPI_Send(s, 4, MPI_INT, 1, 3, MPI_COMM_WORLD);
  } else {
    buf[0] = buf[1] = buf[2] = -1;
    int err = MPI_Recv(buf, 2, MPI_INT, 0, 3, MPI_COMM_WORLD, &st);
    int cls = MPI_SUCCESS;
    MPI_Error_class(err, &cls);
    if (cls != MPI_ERR_TRUNCATE) FAIL("truncated recv: error class %d, expected MPI_ERR_TRUNCATE", cls);
    if (buf[0] != 20 || buf[1] != 21 || buf[2] != -1) FAIL("truncated recv: buffer %d,%d,%d", buf[0], buf[1], buf[2]);
  }
  MPI_Comm_set_errhandler(MPI_COMM_WORLD, MPI_ERRORS_ARE_FATAL);
  /* the connection still works after the error */
  int x = rank, y = -1;
  MPI_Sendrecv(&x, 1, MPI_INT, 1 - rank, 4, &y, 1, MPI_INT, 1 - rank, 4, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
  if (y != 1 - rank) FAIL("sendrecv after truncation: got %d", y);
  fprintf(stderr, "[test_mv2_probe] rank %d: 5 truncation ok\n", rank);

  /* 6. Comm-free drain: an unreceived message on a freed communicator
   *    (erroneous program). MPIR_Comm_delete_internal iprobes it and receives
   *    it into a 0-byte buffer (FI_ETRUNC), frees the comm anyway, and reports
   *    "**commhasunmatched" (MPI_ERR_OTHER). It must not hang, and the message
   *    must not leak into the next communicator, which reuses the context id. */
#if defined(MPICH_NUMVERSION) && MPICH_NUMVERSION >= 40000000
  /* (MPICH 3.x, e.g. MVAPICH2 2.3.x, has no comm-free drain) */
  MPI_Comm_set_errhandler(MPI_COMM_WORLD, MPI_ERRORS_RETURN);
  MPI_Comm dup;
  MPI_Comm_dup(MPI_COMM_WORLD, &dup); /* inherits MPI_ERRORS_RETURN */
  if (rank == 0) {
    int s[4] = {30, 31, 32, 33};
    MPI_Send(s, 4, MPI_INT, 1, 6, dup);
  }
  MPI_Barrier(dup); /* message is ahead of rank 0's barrier traffic */
  int ferr = MPI_Comm_free(&dup);
  int fcls = MPI_SUCCESS;
  MPI_Error_class(ferr, &fcls);
  if (rank == 1 && fcls != MPI_ERR_OTHER) FAIL("comm free with unmatched message: class %d, expected MPI_ERR_OTHER", fcls);
  /* (don't print the MPI error string: the suite greps for "error stack") */
  if (rank == 1)
    fprintf(stderr, "[test_mv2_probe] rank 1: comm free reported unmatched message, class %d (as required)\n", fcls);
  if (rank == 0 && ferr != MPI_SUCCESS) FAIL("comm free on sender: error %d", ferr);
  MPI_Comm_set_errhandler(MPI_COMM_WORLD, MPI_ERRORS_ARE_FATAL);
  MPI_Comm dup2;
  MPI_Comm_dup(MPI_COMM_WORLD, &dup2);
  MPI_Iprobe(MPI_ANY_SOURCE, MPI_ANY_TAG, dup2, &flag, &st);
  if (flag) FAIL("drained message leaked into a new communicator (tag %d)", st.MPI_TAG);
  MPI_Comm_free(&dup2);
  MPI_Barrier(MPI_COMM_WORLD);
  fprintf(stderr, "[test_mv2_probe] rank %d: 6 comm-free drain ok\n", rank);
#else
  fprintf(stderr, "[test_mv2_probe] rank %d: 6 comm-free drain skipped (MPICH < 4)\n", rank);
#endif

  if (rank == 0) printf("PASS: probe/mprobe/truncation/comm-free drain under SST\n");
  MPI_Finalize();
  return 0;
}
