/*
 * Unit tests for mo_bench_stats — the pure maths of the B-043 threshold
 * calibration (REQ-FUNC-06).
 *
 * The sweep geometry and the percentile convention are load-bearing: the
 * calibration report quotes them, and the percentile indices must stay in
 * lockstep with mo_router_percentiles (the live window maths) so the bench
 * numbers and the SIEM stats mean the same thing.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "momaldds/mo_bench_stats.h"
}

#include <algorithm>
#include <cstring>

namespace {

TEST_CASE("size sweep is geometric x2 within [min, max]", "[bench-stats]") {
  unsigned long out[64];

  SECTION("exact powers") {
    REQUIRE(mo_bench_size_sweep(out, 64, 64, 256) == 3);
    REQUIRE(out[0] == 64);
    REQUIRE(out[1] == 128);
    REQUIRE(out[2] == 256);
  }

  SECTION("max not a multiple of min stops below it") {
    /* 1,2,4,8 — 16 would exceed 10 */
    REQUIRE(mo_bench_size_sweep(out, 64, 1, 10) == 4);
    REQUIRE(out[3] == 8);
  }

  SECTION("min > max writes nothing") {
    REQUIRE(mo_bench_size_sweep(out, 64, 256, 64) == 0);
  }

  SECTION("min == 0 is invalid") {
    REQUIRE(mo_bench_size_sweep(out, 64, 0, 1024) == 0);
  }

  SECTION("max_out caps the count") {
    REQUIRE(mo_bench_size_sweep(out, 2, 64, 1048576) == 2);
    REQUIRE(out[0] == 64);
    REQUIRE(out[1] == 128);
  }

  SECTION("min == max is a single entry") {
    REQUIRE(mo_bench_size_sweep(out, 64, 8192, 8192) == 1);
    REQUIRE(out[0] == 8192);
  }

  SECTION("no overflow past max_size") {
    /* 2^63 doubles past ULONG_MAX without wrapping: the sweep must stop
     * at the largest power <= max_size, never emit a wrapped value. */
    unsigned long huge = 0x7FFFFFFFFFFFFFFFUL; /* 2^63 - 1 */
    size_t n = mo_bench_size_sweep(out, 64, 1, huge);
    REQUIRE(n > 0);
    for (size_t i = 0; i < n; ++i) {
      REQUIRE(out[i] <= huge);
      if (i + 1 < n) {
        REQUIRE(out[i + 1] == out[i] * 2);
      }
    }
    REQUIRE(out[n - 1] == 0x4000000000000000UL); /* 2^62: 2^63 > huge */
  }
}

TEST_CASE("percentile matches the mo_router index convention", "[bench-stats]") {
  unsigned long long samples[10];
  for (int i = 0; i < 10; ++i) {
    samples[i] = static_cast<unsigned long long>(i + 1); /* 1..10 */
  }

  SECTION("sorted input: p50 = sorted[n/2], p99 = sorted[(99n)/100]") {
    REQUIRE(mo_bench_percentile(samples, 10, 50) == 6); /* sorted[5] */
    REQUIRE(mo_bench_percentile(samples, 10, 99) == 10); /* sorted[9] */
    REQUIRE(mo_bench_percentile(samples, 10, 0) == 1); /* sorted[0] */
    REQUIRE(mo_bench_percentile(samples, 10, 100) == 10); /* clamped */
  }

  SECTION("unsorted input is handled (copy is sorted)") {
    unsigned long long unsorted[10] = {10, 1, 9, 2, 8, 3, 7, 4, 6, 5};
    REQUIRE(mo_bench_percentile(unsorted, 10, 50) == 6);
    REQUIRE(mo_bench_percentile(unsorted, 10, 99) == 10);
    /* the caller's array must be untouched */
    REQUIRE(unsorted[0] == 10);
    REQUIRE(unsorted[9] == 5);
  }

  SECTION("single sample") {
    unsigned long long one = 42;
    REQUIRE(mo_bench_percentile(&one, 1, 50) == 42);
    REQUIRE(mo_bench_percentile(&one, 1, 99) == 42);
  }

  SECTION("empty / NULL / bad pct") {
    REQUIRE(mo_bench_percentile(samples, 0, 50) == 0);
    REQUIRE(mo_bench_percentile(nullptr, 10, 50) == 0);
    REQUIRE(mo_bench_percentile(samples, 10, 101) == 0);
  }
}

TEST_CASE("crossing size is where a overtakes b", "[bench-stats]") {
  unsigned long sizes[4] = {100, 200, 300, 400};

  SECTION("first strict win") {
    unsigned long long a[4] = {10, 5, 8, 3};
    unsigned long long b[4] = {8, 9, 7, 9};
    /* i=0: 10 >= 8; i=1: 5 < 9 -> size 200 */
    REQUIRE(mo_bench_crossing_size(sizes, 4, a, b) == 200);
  }

  SECTION("a never wins") {
    unsigned long long a[3] = {10, 11, 12};
    unsigned long long b[3] = {9, 10, 11};
    REQUIRE(mo_bench_crossing_size(sizes, 3, a, b) == 0);
  }

  SECTION("ties do not count as a win") {
    unsigned long long a[2] = {7, 7};
    unsigned long long b[2] = {7, 8};
    REQUIRE(mo_bench_crossing_size(sizes, 2, a, b) == 200);
  }

  SECTION("degenerate inputs") {
    unsigned long long a[1] = {1};
    unsigned long long b[1] = {2};
    REQUIRE(mo_bench_crossing_size(sizes, 0, a, b) == 0);
    REQUIRE(mo_bench_crossing_size(nullptr, 1, a, b) == 0);
    REQUIRE(mo_bench_crossing_size(sizes, 1, nullptr, b) == 0);
    REQUIRE(mo_bench_crossing_size(sizes, 1, a, nullptr) == 0);
  }
}

} /* namespace */