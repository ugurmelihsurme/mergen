/*
 * mo_bench — size-sweep latency benchmark for threshold calibration (B-043).
 *
 * Answers one question with data: is the 8192 B policy threshold (REQ-FUNC-05
 * / REQ-FUNC-06) calibrated? The size threshold in mo_policy_decide chooses
 * between prefer_small (cyclone) and prefer_large (fastdds), so the
 * measurement pair is exactly that pair — measured in-process, one backend
 * at a time, one outstanding message at a time (the B-021/B-031 round-trip
 * pattern): t0 just before mal_ctx_send_message, t1 just after
 * mal_ctx_recv_message returns, CLOCK_MONOTONIC microseconds — the same
 * basis as the B-042 decide log. ZMQ is deliberately absent: its vtable
 * carries no send/recv ops, and the backlog rule is explicit that no
 * ZMQ<->DDS threshold is tuned.
 *
 * Per (backend, size) the tool reports p50/p99 (mo_bench_stats, the same
 * index convention as the live router window) and, when both members of
 * the pair were measured over the same sweep, the crossing size — the
 * first sweep point where fastdds p50 strictly beats cyclone p50 — plus
 * a verdict against the threshold.
 *
 * Output is CSV on stdout (or --out FILE); human progress goes to stderr.
 * Exit codes are script-friendly: 0 measured, 2 bad usage, 3 measurement
 * failure (backend unavailable, timeout, payload mismatch).
 *
 * MIT — mo_dds_app
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mal.h"
#include "mal_ctx.h"
#include "mal_endpoint.h"
#include "mal_message.h"
#include "mal_poller.h"
#include "momaldds/backend_ops.h"
#include "momaldds/mo_bench_stats.h"

#define POLL_TIMEOUT_MS 5000
#define SWEEP_MAX 96 /* 1..2^62 doubling needs 63 entries; 96 is generous */
#define MAX_BACKENDS 2

typedef struct {
  unsigned long min_size;
  unsigned long max_size;
  size_t samples;
  size_t warmup;
  unsigned long threshold;
  FILE *out; /* CSV sink (stdout by default) */
} bench_params_t;

typedef struct {
  const char *name;
  unsigned long sizes[SWEEP_MAX];
  size_t n_sizes;
  unsigned long long p50[SWEEP_MAX];
  unsigned long long p99[SWEEP_MAX];
} bench_result_t;

/* Same basis as mo_router_emit.c / app_router.c (B-042 decide log). */
static unsigned long long now_us(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long long)ts.tv_sec * 1000000ull +
         (unsigned long long)(ts.tv_nsec / 1000);
}

/* Deterministic payload pattern: any byte mix works, the point is that a
 * chunk-framing bug (MODC) shows up as a memcmp mismatch, never as a
 * plausible-looking number. */
static void fill_pattern(char *body, size_t n) {
  size_t i;
  for (i = 0; i < n; ++i) {
    body[i] = (char)(i % 251);
  }
}

static int fail(const char *backend, unsigned long size, size_t sample,
                const char *what) {
  fprintf(stderr, "mo_bench: %s: size=%lu sample=%zu: %s\n", backend, size,
          sample, what);
  return 3;
}

/* One round-trip: build message (mirrors the B-021/B-031 test setup), t0,
 * send, poll, recv, t1, verify the payload came back bit-identical.
 * Returns latency in microseconds, or -1 on failure (message already
 * cleaned up; detail printed by the caller's error path). */
static long long round_trip(mal_ctx_t *ctx, mal_endpoint_t *ep,
                            mal_poller_t *poller, const char *pattern,
                            unsigned body_len, unsigned long tid) {
  mal_message_t *msg = mal_message_new_void();
  mal_message_t *rx = NULL;
  mal_endpoint_t *ready = NULL;
  char *body;
  unsigned long long t0, t1;
  long long latency = -1;

  if (!msg) {
    return -1;
  }
  char *uri_to = strdup("dds://localhost/1/2/3/chan0");
  char *uri_from = strdup("dds://localhost/1/2/3/4/chan0");
  body = (char *)malloc(body_len ? body_len : 1);
  if (!uri_to || !uri_from || !body) {
    free(uri_to);
    free(uri_from);
    free(body);
    mal_message_destroy(&msg, NULL);
    return -1;
  }
  memcpy(body, pattern, body_len);

  mal_message_set_uri_to(msg, uri_to);
  mal_message_set_free_uri_to(msg, true);
  mal_message_set_uri_from(msg, uri_from);
  mal_message_set_free_uri_from(msg, true);
  mal_message_set_body(msg, body);
  mal_message_set_body_length(msg, body_len);
  mal_message_set_transaction_id(msg, tid);
  mal_message_set_service_area(msg, 1);
  mal_message_set_service(msg, 2);
  mal_message_set_operation(msg, 3);

  t0 = now_us();
  int rc = mal_ctx_send_message(ctx, ep, msg);
  if (rc == 0) {
    rc = mal_ctx_poller_wait(ctx, poller, &ready, POLL_TIMEOUT_MS);
    if (rc == 0 && ready == ep) {
      rc = mal_ctx_recv_message(ctx, ready, &rx);
    }
  }
  t1 = now_us();

  if (rc != 0) {
    mal_message_destroy(&rx, NULL);
    mal_message_destroy(&msg, NULL);
    return -1;
  }
  if (!rx || mal_message_get_body_length(rx) != body_len ||
      (body_len && memcmp(mal_message_get_body(rx), pattern, body_len) != 0)) {
    mal_message_destroy(&rx, NULL);
    mal_message_destroy(&msg, NULL);
    return -2; /* payload integrity failure — distinct from a timeout */
  }

  latency = (long long)(t1 - t0);
  mal_message_destroy(&rx, NULL);
  mal_message_destroy(&msg, NULL);
  return latency;
}

/* Measure one backend over the sweep. Fills out->p50/p99 per size;
 * returns 0 on success, 3 on measurement failure. */
static int measure_backend(const char *name, const bench_params_t *p,
                           bench_result_t *out) {
  mo_backend_t *backend = mo_backend_create(name, "localhost", "0");
  mal_ctx_t *ctx = NULL;
  mal_uri_t *uri = NULL;
  mal_endpoint_t *ep = NULL;
  mal_poller_t *poller = NULL;
  void *epd = NULL, *pd = NULL;
  int ep_bound = 0, poller_bound = 0;
  char *pattern = NULL;
  unsigned long long *lat = NULL;
  int rc = 3;
  size_t s, i;

  out->name = name;
  if (!backend) {
    fprintf(stderr, "mo_bench: %s: backend create failed\n", name);
    return 3;
  }
  if (mo_backend_start(backend) != 0) {
    fprintf(stderr, "mo_bench: %s: backend start failed\n", name);
    goto done;
  }
  ctx = mo_backend_get_mal_ctx(backend);
  if (!ctx) {
    fprintf(stderr, "mo_bench: %s: no mal_ctx after start\n", name);
    goto done;
  }

  /* Endpoint + poller: the exact B-021/B-031 in-process setup. */
  uri = mal_ctx_create_uri(ctx, (char *)"localhost/1/2/3/chan0");
  ep = uri ? mal_endpoint_new(ctx, uri) : NULL;
  epd = ep ? mal_ctx_create_endpoint(ctx, ep) : NULL;
  if (!uri || !ep || !epd) {
    fprintf(stderr, "mo_bench: %s: endpoint setup failed\n", name);
    goto done;
  }
  ep_bound = 1;
  poller = mal_poller_new(ctx);
  pd = poller ? mal_ctx_create_poller(ctx, poller) : NULL;
  if (!poller || !pd || mal_ctx_poller_add_endpoint(ctx, poller, ep) != 0) {
    fprintf(stderr, "mo_bench: %s: poller setup failed\n", name);
    goto done;
  }
  poller_bound = 1;

  out->n_sizes =
      mo_bench_size_sweep(out->sizes, SWEEP_MAX, p->min_size, p->max_size);
  if (out->n_sizes == 0) {
    fprintf(stderr, "mo_bench: %s: empty size sweep\n", name);
    goto done;
  }

  lat = (unsigned long long *)malloc(p->samples * sizeof(*lat));
  pattern = (char *)malloc(p->max_size ? p->max_size : 1);
  if (!lat || !pattern) {
    fprintf(stderr, "mo_bench: %s: out of memory\n", name);
    goto done;
  }

  /* Warmup: discovery/first-write cost belongs to nobody's p99. */
  fill_pattern(pattern, p->min_size);
  for (i = 0; i < p->warmup; ++i) {
    if (round_trip(ctx, ep, poller, pattern, (unsigned)p->min_size,
                   (unsigned long)i) < 0) {
      rc = fail(name, p->min_size, i, "warmup round-trip failed");
      goto done;
    }
  }

  for (s = 0; s < out->n_sizes; ++s) {
    unsigned long size = out->sizes[s];
    fill_pattern(pattern, size);
    for (i = 0; i < p->samples; ++i) {
      long long lat_i =
          round_trip(ctx, ep, poller, pattern, (unsigned)size, (unsigned long)i);
      if (lat_i == -2) {
        rc = fail(name, size, i, "payload mismatch (chunk framing?)");
        goto done;
      }
      if (lat_i < 0) {
        rc = fail(name, size, i, "round-trip failed/timeout");
        goto done;
      }
      lat[i] = (unsigned long long)lat_i;
    }
    out->p50[s] = mo_bench_percentile(lat, p->samples, 50);
    out->p99[s] = mo_bench_percentile(lat, p->samples, 99);
    fprintf(stderr, "mo_bench: %s size=%lu B: p50=%llu us p99=%llu us\n", name,
            size, out->p50[s], out->p99[s]);
    fprintf(p->out, "%s,%lu,%zu,%llu,%llu\n", name, size, p->samples,
            out->p50[s], out->p99[s]);
  }
  rc = 0;

done:
  free(pattern);
  free(lat);
  if (poller_bound) {
    mal_ctx_poller_del_endpoint(ctx, poller, ep);
    mal_ctx_destroy_poller(ctx, &pd);
  }
  if (ep_bound) {
    mal_endpoint_destroy(&ep);
  }
  mo_backend_stop(backend);
  mo_backend_destroy(backend);
  return rc;
}

static void usage(const char *argv0) {
  fprintf(stderr,
          "usage: %s [options]\n"
          "  --backend NAME     measure NAME: cyclone | fastdds\n"
          "                     (default: both compiled-in members of the\n"
          "                     prefer_small/prefer_large pair)\n"
          "  --min BYTES        sweep start (default 64)\n"
          "  --max BYTES        sweep end, inclusive (default 262144)\n"
          "  --samples N        samples per size (default 200)\n"
          "  --warmup N         discarded warmup round-trips per backend\n"
          "                     (default 16)\n"
          "  --threshold BYTES  policy threshold the crossing is judged\n"
          "                     against (default 8192)\n"
          "  --out FILE         CSV output (default stdout)\n",
          argv0);
}

int main(int argc, char **argv) {
  bench_params_t p = {64, 262144, 200, 16, 8192, stdout};
  const char *only = NULL;
  bench_result_t results[MAX_BACKENDS];
  size_t n_results = 0;
  size_t i;
  int rc = 0;

  for (int a = 1; a < argc; ++a) {
    const char *arg = argv[a];
    const char *val = (a + 1 < argc) ? argv[a + 1] : NULL;
#define NEXT_OPT()                                                                   \
  do {                                                                               \
    if (!val) {                                                                       \
      usage(argv[0]);                                                                 \
      return 2;                                                                       \
    }                                                                                 \
    ++a;                                                                              \
  } while (0)
    if (strcmp(arg, "--backend") == 0) {
      NEXT_OPT();
      only = val;
    } else if (strcmp(arg, "--min") == 0) {
      NEXT_OPT();
      p.min_size = strtoul(val, NULL, 10);
    } else if (strcmp(arg, "--max") == 0) {
      NEXT_OPT();
      p.max_size = strtoul(val, NULL, 10);
    } else if (strcmp(arg, "--samples") == 0) {
      NEXT_OPT();
      p.samples = strtoul(val, NULL, 10);
    } else if (strcmp(arg, "--warmup") == 0) {
      NEXT_OPT();
      p.warmup = strtoul(val, NULL, 10);
    } else if (strcmp(arg, "--threshold") == 0) {
      NEXT_OPT();
      p.threshold = strtoul(val, NULL, 10);
    } else if (strcmp(arg, "--out") == 0) {
      NEXT_OPT();
      p.out = fopen(val, "w");
      if (!p.out) {
        fprintf(stderr, "mo_bench: cannot open %s\n", val);
        return 2;
      }
    } else if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
      usage(argv[0]);
      return 0;
    } else {
      fprintf(stderr, "mo_bench: unknown option %s\n", arg);
      usage(argv[0]);
      return 2;
    }
#undef NEXT_OPT
  }

  if (p.min_size == 0 || p.min_size > p.max_size || p.samples == 0) {
    fprintf(stderr, "mo_bench: need 1 <= --min <= --max and --samples >= 1\n");
    return 2;
  }

  mo_backend_registry_init();

  /* Self-describing CSV: one header line, then one row per measured
   * (backend, size) as the sweep progresses. */
  fprintf(p.out, "backend,size_bytes,samples,p50_us,p99_us\n");

  /* The size threshold only ever chooses between prefer_small and
   * prefer_large (cyclone, fastdds) — that is the measured pair. */
  static const char *pair[MAX_BACKENDS] = {"cyclone", "fastdds"};
  for (i = 0; i < MAX_BACKENDS; ++i) {
    if (only && strcmp(only, pair[i]) != 0) {
      continue;
    }
    if (!mo_backend_available(pair[i])) {
      fprintf(stderr, "mo_bench: backend %s not compiled in — skipping\n",
              pair[i]);
      continue;
    }
    if (measure_backend(pair[i], &p, &results[n_results]) != 0) {
      rc = 3;
      break;
    }
    ++n_results;
  }

  if (rc != 0) {
    goto done;
  }
  if (n_results == 0) {
    fprintf(stderr,
            "mo_bench: no backend measured (need cyclone or fastdds compiled "
            "in)\n");
    rc = 3;
    goto done;
  }

  if (n_results == 2) {
    /* Same sweep for both (deterministic geometry): crossing is defined.
     * a = fastdds (results[1]), b = cyclone (results[0]). */
    unsigned long cross = mo_bench_crossing_size(results[0].sizes,
                                                 results[0].n_sizes,
                                                 results[1].p50,
                                                 results[0].p50);
    if (results[0].n_sizes != results[1].n_sizes) {
      fprintf(stderr, "mo_bench: sweep length mismatch — no verdict\n");
    } else if (cross == 0) {
      fprintf(stderr,
              "mo_bench: verdict: fastdds p50 never beats cyclone p50 up to "
              "%lu B — threshold %lu B not falsifiable in this range\n",
              results[0].sizes[results[0].n_sizes - 1], p.threshold);
    } else if (cross <= p.threshold) {
      fprintf(stderr,
              "mo_bench: verdict: crossover at %lu B <= threshold %lu B — "
              "calibrated\n",
              cross, p.threshold);
    } else {
      fprintf(stderr,
              "mo_bench: verdict: crossover at %lu B > threshold %lu B — NOT "
              "calibrated: sizes in (%lu, %lu] B go to fastdds while cyclone "
              "is faster\n",
              cross, p.threshold, p.threshold, cross);
    }
  }

done:
  if (p.out && p.out != stdout) {
    fclose(p.out);
  }
  return rc;
}