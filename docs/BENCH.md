# BENCH.md — size-sweep calibration of the routing threshold (B-043 / REQ-FUNC-06)

This report answers the question the 8192 B default threshold has been carrying
since B-041 without data: **is `size_threshold_bytes = 8192` calibrated?**
The threshold is the default signal in `mo_policy_decide` (step 3): a message
whose body is `<= threshold` goes to `prefer_small` (**cyclone**), above it to
`prefer_large` (**fastdds**). `docs/MO_ROUTER.md` §limits flagged this as
"not calibrated" — this is the measurement that resolves the flag.

## Method

Tool: `tools/mo_bench` (built in every configuration; measures whatever member
of the cyclone/fastdds pair is compiled in). ZMQ is deliberately absent: its
`backend_ops` vtable carries no send/recv ops, and the backlog rule for B-043
is explicit — no ZMQ↔DDS threshold is tuned.

- **Topology:** in-process round-trip per backend — one writer + reader on the
  same topic, the exact B-021/B-031 pattern. Both backends pay the same shared
  codec (MODS v1 / MODC chunk framing in `mo_dds_core.c`); what differs is the
  backend path (MAL encode → DDS sample → delivery → decode → MAL decode).
- **Timing:** one outstanding message at a time. `t0` immediately before
  `mal_ctx_send_message`, `t1` immediately after `mal_ctx_recv_message`
  returns — `CLOCK_MONOTONIC` microseconds, the same basis as the B-042
  decide log. Every payload is verified bit-identical on arrival (a chunk
  framing bug shows up as a hard failure, never as a plausible number).
- **Sweep:** geometric ×2 from 64 B to 256 KB (13 sizes,
  `mo_bench_size_sweep`), 200 samples per (backend, size), 16 discarded
  warmup round-trips per backend so discovery/first-write cost never lands in
  a percentile. Percentiles use the `mo_router_percentiles` index convention
  (`mo_bench_stats`, unit-tested).
- **Reproducibility:** two full runs on the same machine (2026-12-13,
  `build-bench` tree: Release, cyclone + fastdds ON, `-DSANITIZER=OFF` —
  cyclonedds and fastdds both declare a `SANITIZER` cache entry and only one
  can own it; the command line settles it for both). The verdict below is
  identical in both runs.

### Limitations (read before acting on the numbers)

1. **In-process, single machine.** The measurement isolates the backend path;
   a multi-process deployment adds broker/network hops on top. The *relative*
   crossover should carry over, the absolute µs will not.
2. **Backends measured sequentially** in one process (cyclone first, then
   fastdds), each with its own warmup. Cache/thermal order effects are
   possible but the gaps below (≥ 1.5× at most sizes) are far larger than any
   plausible order effect.
3. **Sweep ceiling.** The sweep stops at 256 KB because that is the demo-scale
   message size the repo has been exercising. The measured crossover sits at
   the ceiling — the true crossover may lie beyond it (see Verdict).

## Results (run 1 of 2; µs)

| size (B) | cyclone p50 | cyclone p99 | fastdds p50 | fastdds p99 | p50 winner |
|---------:|------------:|------------:|------------:|------------:|:-----------|
|      64 |   2 |   4 |   2 |     7 | tie |
|     128 |   2 |   4 |   3 |     6 | cyclone |
|     256 |   2 |   5 |   4 |    10 | cyclone |
|     512 |   2 |   4 |   5 |    12 | cyclone |
|    1024 |   2 |   4 |   5 |    11 | cyclone |
|    2048 |   2 |   4 |   8 |    17 | cyclone |
|    4096 |   4 |   6 |   9 |    23 | cyclone |
|    8192 |   5 |   9 |  11 |    18 | cyclone |
|   16384 |   8 |  20 |  19 |    39 | cyclone |
|   32768 |  14 |  32 |  23 |    45 | cyclone |
|   65536 |  25 | 151 |  41 |    60 | cyclone |
|  131072 |  48 | 309 |  71 |   300 | cyclone |
|  262144 | 338 | 375 | 136 |  3289 | **fastdds** |

Run 2 confirms every load-bearing number: cyclone 262144 B p50 = 331 µs,
fastdds 262144 B p50 = 133 µs, crossover unchanged.

## Verdict

**The 8192 B threshold is NOT calibrated.** The measured p50 crossover — the
first sweep size where fastdds strictly beats cyclone — is **262144 B**, the
ceiling of the sweep, not ≤ 8192 B. Concretely:

1. **Up to 131072 B, cyclone is faster at every size** (p50 gap grows from
   1 µs at 128 B to 23 µs at 131072 B). Every message in (8192, 131072] B is
   routed to fastdds by the current threshold while cyclone carries it faster.
2. **At 262144 B fastdds wins p50** (136 vs 338 µs, 2.5×) — but its **p99 tail
   is ~9–14× worse** (3289 / 5258 µs across the two runs vs 375 / 396 µs for
   cyclone). Even at the one size where fastdds wins the median, cyclone is
   the more predictable transport in this range.
3. fastdds' per-message cost climbs faster with size from ~2 KB up (8 µs vs
   2 µs at 2048 B), consistent with its chunked-sample path doing more work
   per byte than cyclone's at these sizes.

### What to do with this (decision, not measurement)

- The threshold is an operator knob: `size_threshold_bytes` in
  `config/mo_dds_router.json` overrides the compiled-in default (B-041).
  Raising it is a config change, not a code change.
- **Recommendation:** before moving the default, extend the sweep past 256 KB
  (e.g. 512 KB / 1 MB / 4 MB) to locate the true crossover — it is currently
  known only to be ≥ 262144 B. If the crossover stays above the largest
  message the deployment actually sends, the honest calibration is to raise
  the threshold above that ceiling (cyclone carries everything) or to revisit
  locked decision #1 (fastdds = large-message transport) with this data in
  hand. Both are user decisions; this report supplies the data, not the
  verdict on the locked decision.
- **Follow-up candidate (separate item):** fastdds' p99 tail at 256 KB
  (3.3–5.3 ms) — likely sample-pool growth / chunk reassembly; worth its own
  investigation, not folded into calibration.

## Reproduce

```bash
cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release \
      -DMO_TRANSPORT_DDS_CYCLONE=ON -DMO_TRANSPORT_DDS_FASTDDS=ON -DSANITIZER=OFF
cmake --build build-bench -j"$(nproc)"
./build-bench/tools/mo_bench --out bench.csv        # defaults: 64..262144 B, 200 samples
```

The tool prints one CSV row per (backend, size) — `backend,size_bytes,samples,
p50_us,p99_us` — and the verdict line on stderr. `--min/--max/--samples/
--warmup/--threshold/--backend` override the sweep; exit codes: 0 measured,
2 bad usage, 3 measurement failure.