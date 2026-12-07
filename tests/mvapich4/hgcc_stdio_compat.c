/* hgcc's replacement <stdio.h> maps stdout/stderr to hgcc_stdout() and
 * hgcc_stderr(), and the hgcc-built libmpi.a references them, but neither
 * libhg nor the hgcc MV2 support objects define them (libhg exports
 * sst_hg_stdout/sst_hg_stderr).  Any MVAPICH2 path that prints therefore dies
 * with "undefined symbol: hgcc_stderr".  Linked into the mv2 builds only.
 * Compiled with plain clang-22 (not hgcc) so stdio.h is the system header. */
#include <stdio.h>

FILE* sst_hg_stdout(void);
FILE* sst_hg_stderr(void);

__attribute__((weak)) FILE* hgcc_stdout(void) { return sst_hg_stdout(); }
__attribute__((weak)) FILE* hgcc_stderr(void) { return sst_hg_stderr(); }

/* hgcc's replacement <stdlib.h> redirects setenv/putenv to hgcc_setenv/
 * hgcc_putenv, which libhg does not define either. MPICH 4 (MVAPICH 4.x) uses
 * them for libfabric hints (FI_UNIVERSE_SIZE) and MPL_putenv; libfabric reads
 * the real process environment, so forward to libc. */
#include <stdlib.h>
__attribute__((weak)) int hgcc_setenv(const char* n, const char* v, int o) { return setenv(n, v, o); }
__attribute__((weak)) int hgcc_putenv(char* s) { return putenv(s); }
