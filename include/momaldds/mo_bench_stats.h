/*
 * mo_bench_stats.h — pure benchmark maths for the B-043 threshold
 * calibration (REQ-FUNC-06).
 *
 * Same discipline as mo_policy.c / mo_router.c: pure logic over
 * caller-owned arrays — no transport, no clock, no JSON. (One bounded
 * malloc: the percentile sort copy — qsort needs a contiguous scratch
 * and the caller's array must stay untouched.) The measurement tool
 * (tools/mo_bench.c) owns the sampling; this header owns the geometry
 * (size sweep), the order statistics (percentiles, same index
 * convention as mo_router_percentiles) and the calibration crossing
 * point.
 *
 * MIT — mo_dds_app
 */
#ifndef MOMALDDS_MO_BENCH_STATS_H
#define MOMALDDS_MO_BENCH_STATS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Geometric (×2) size sweep: writes min_size, min_size*2, min_size*4, ...
 * while the value is <= max_size, into out[0 .. max_out).
 *
 * Returns the number of entries written (<= max_out).
 * Returns 0 when: out is NULL, max_out is 0, min_size is 0, or
 * min_size > max_size. Overflow-safe: never writes a value > max_size.
 */
size_t mo_bench_size_sweep(unsigned long *out, size_t max_out,
                           unsigned long min_size, unsigned long max_size);

/* Percentile (µs) over n latency samples. Sorts a COPY — the caller's
 * array is untouched. Index convention identical to mo_router_percentiles:
 * p50 = sorted[n/2], p99 = sorted[(99*n)/100], clamped to n-1.
 *
 * Returns 0 when samples is NULL, n is 0, pct is outside [0, 100], or
 * the sort copy cannot be allocated.
 */
unsigned long long mo_bench_percentile(const unsigned long long *samples,
                                       size_t n, unsigned pct);

/* Calibration crossing: the first sweep size at which latency_a becomes
 * strictly smaller than latency_b (a overtakes b), or 0 when a never
 * beats b (or n is 0 / any array is NULL). All arrays must hold n
 * entries; sizes must be ascending (the sweep guarantees it).
 *
 * Use case: a = large-message backend, b = small-message backend — the
 * crossing size is where the policy threshold should sit.
 */
unsigned long mo_bench_crossing_size(const unsigned long *sizes, size_t n,
                                     const unsigned long long *latency_a,
                                     const unsigned long long *latency_b);

#ifdef __cplusplus
}
#endif

#endif /* MOMALDDS_MO_BENCH_STATS_H */