/*
 * mo_bench_stats.c — pure benchmark maths for the B-043 threshold
 * calibration (REQ-FUNC-06).
 *
 * Discipline like mo_policy.c / mo_router.c: caller-owned arrays, no
 * transport, no clock, no JSON. The one exception is the percentile sort
 * copy (one bounded malloc — qsort needs a contiguous scratch; the
 * caller's array must stay untouched because the tool quotes it).
 *
 * MIT — mo_dds_app
 */
#include "momaldds/mo_bench_stats.h"

#include <stdlib.h>
#include <string.h>

size_t mo_bench_size_sweep(unsigned long *out, size_t max_out,
                           unsigned long min_size, unsigned long max_size) {
    size_t n = 0;

    if (!out || max_out == 0 || min_size == 0 || min_size > max_size) {
        return 0;
    }

    unsigned long v = min_size;
    while (n < max_out && v <= max_size) {
        out[n++] = v;
        /* Doubling would pass max_size (or wrap): stop after this entry.
         * The guard also proves v*2 below can never overflow. */
        if (v > max_size / 2) {
            break;
        }
        v *= 2;
    }
    return n;
}

static int cmp_ull(const void *a, const void *b) {
    unsigned long long x = *(const unsigned long long *)a;
    unsigned long long y = *(const unsigned long long *)b;
    return (x > y) - (x < y);
}

unsigned long long mo_bench_percentile(const unsigned long long *samples,
                                       size_t n, unsigned pct) {
    if (!samples || n == 0 || pct > 100) {
        return 0;
    }

    unsigned long long *scratch = malloc(n * sizeof *scratch);
    if (!scratch) {
        return 0; /* allocation failure degrades to "no data", never a crash */
    }
    memcpy(scratch, samples, n * sizeof *scratch);
    qsort(scratch, n, sizeof *scratch, cmp_ull);

    /* Index convention identical to mo_router_percentiles:
     * p50 = sorted[n/2], p99 = sorted[(99*n)/100], clamped to n-1. */
    size_t idx = (size_t)pct * n / 100;
    if (idx > n - 1) {
        idx = n - 1;
    }
    unsigned long long result = scratch[idx];
    free(scratch);
    return result;
}

unsigned long mo_bench_crossing_size(const unsigned long *sizes, size_t n,
                                     const unsigned long long *latency_a,
                                     const unsigned long long *latency_b) {
    if (!sizes || !latency_a || !latency_b || n == 0) {
        return 0;
    }
    for (size_t i = 0; i < n; ++i) {
        if (latency_a[i] < latency_b[i]) {
            return sizes[i];
        }
    }
    return 0; /* a never strictly beats b */
}