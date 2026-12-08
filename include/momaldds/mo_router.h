/*
 * mo_router — runtime reporting layer (B-042 / REQ-REP-01).
 *
 * Glues the policy engine (mo_policy.h, B-041) to the real send path: every
 * message a backend actually carries produces one `mo.routing.decide` record,
 * and every `reporting.stats_window_sec` window one `mo.routing.stats` summary
 * per registered backend (schema fixed in ARCHITECTURE.md "Raporlama şeması").
 *
 * Layering (same pattern as mo_policy.c / mo_policy_config.c):
 *   - mo_router.c      pure core: slots, counters, window maths, percentiles,
 *                      config parsing. No transport, no logging, no clock —
 *                      unit-tested in every configuration (tests/test_router).
 *   - mo_router_emit.c runtime glue: the process singleton, the note_tx /
 *                      note_rx hooks the backends call from their binding,
 *                      record emission through mo_log, window ticking.
 *                      Proven live by scripts/check_routing.sh.
 *
 * Real counters: the notes come from the backend binding hooks (the mal_ctx
 * send/recv choke point), NOT from the vtable wrapper — MO_LOG.md §7 pinned
 * the wrapper counters at 0 for ZMQ because messages flow through mal_ctx.
 * Cumulative counts are mirrored into mo_backend_t.stats so the existing
 * consumers (demo exit print, mo.process.stop) tell the truth as of B-042.
 *
 * Thread safety: the pure core does not lock — callers serialise. The emit
 * layer locks around every note/flush (actor threads send, main thread
 * shuts down).
 *
 * MIT — mo_dds_app
 */
#ifndef MO_ROUTER_H_INCLUDED
#define MO_ROUTER_H_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "momaldds/mo_policy.h"
#include "mal_library.h" /* mal_message_t */

struct mo_backend; /* mo_backend_t — see momaldds/backend_ops.h */

/* Latency ring capacity per backend. Samples beyond capacity overwrite the
 * oldest: p50/p99 are windowed estimates, not exact order statistics. */
#define MO_ROUTER_LAT_RING 512

/* Stats window (seconds) when the config carries no reporting value. */
#define MO_ROUTER_WINDOW_DEFAULT_SEC 5ull

/* One routable backend slot: policy name + live backend + real counters.
 * tx/rx/errors/fallback_events are cumulative; win_* since the last
 * mo.routing.stats emission; lat[] the window's send-latency samples. */
typedef struct mo_router_slot {
  char name[MO_POLICY_NAME_MAX];
  struct mo_backend *backend; /* borrowed; never owned, may be NULL */
  uint64_t tx_messages;
  uint64_t rx_messages;
  uint64_t errors;
  uint64_t fallback_events;
  uint64_t win_tx;
  uint64_t win_rx;
  uint64_t win_errors;
  uint64_t win_fallback;
  unsigned long long lat[MO_ROUTER_LAT_RING];
  size_t lat_n;    /* samples kept (<= MO_ROUTER_LAT_RING) */
  size_t lat_head; /* next write index */
} mo_router_slot_t;

/* The process router: policy config + registered slots + window state.
 * One per process (the demo initialises one); backend hooks reach it via
 * mo_router_instance(). `lock` serialises the emit layer only — the pure
 * core never touches it. */
typedef struct mo_router {
  mo_policy_config_t cfg;
  mo_router_slot_t slots[MO_POLICY_BACKENDS_MAX];
  size_t n_slots;
  unsigned long long window_sec;      /* stats window, seconds */
  unsigned long long window_start_us; /* CLOCK_MONOTONIC µs of window start */
  int inited;
  pthread_mutex_t lock;
} mo_router_t;

/* --- lifecycle ---------------------------------------------------------- */

/* cfg NULL -> mo_policy_config_default; window_sec 0 -> default (5).
 * Idempotent-ish: re-init resets the struct in place (a stale mutex is
 * re-initialised, never heap-leaked). */
void mo_router_init(mo_router_t *r, const mo_policy_config_t *cfg,
                    unsigned long long window_sec);

/* Releases the lock. Safe to call twice, and safe if never inited. */
void mo_router_shutdown(mo_router_t *r);

/* Registers a live backend under its policy name (name must match a
 * mo_backend_ops name). Duplicate names ignored (first wins); beyond
 * MO_POLICY_BACKENDS_MAX ignored. `backend` may be NULL (name only). */
void mo_router_add_backend(mo_router_t *r, const char *name,
                           struct mo_backend *backend);

/* --- process singleton (backend hooks use this) -------------------------- */

/* Installs (or with NULL, clears) the process-wide router the binding hooks
 * note through. Set once at start-up, before any actor thread runs. */
void mo_router_set_instance(mo_router_t *r);
mo_router_t *mo_router_instance(void);

/* --- pure core (unit-tested; callers serialise) -------------------------- */

/* Index of the slot named `name`, or -1. NULL-safe. */
int mo_router_find_slot(const mo_router_t *r, const char *name);

/* Policy request from a MAL message. size_bytes is the body length — the
 * transport header is excluded (documented proxy; the threshold comparison
 * is body-dominated and B-043 calibrates with its own measurement).
 * override_backend stays NULL: the binding path carries no request-level
 * escape hatch. msg NULL -> an all-unknown request (MO_POLICY_ANY). */
void mo_router_request_from_message(mal_message_t *msg,
                                    mo_policy_request_t *req);

/* Health snapshot for mo_policy_decide: one entry per registered slot,
 * error_rate = win_errors / win_tx — win_tx counts every send attempt,
 * failures included (0 without traffic) — healthy when below
 * cfg.fallback.error_rate_threshold, or always healthy when fallback is
 * disabled. Writes at most `max` entries, returns the count. health
 * entries point at slot names (stable storage). */
size_t mo_router_health(const mo_router_t *r, mo_policy_health_t *health,
                        size_t max);

/* 1 when the stats window has expired at `now_us` (CLOCK_MONOTONIC µs). */
int mo_router_window_expired(const mo_router_t *r, unsigned long long now_us);

/* Records one send attempt in the named slot: cumulative + window tx, the
 * latency sample, and — when rc != 0 — an error. Returns 0, or -1 when the
 * name is not registered. Counter update only; no logging, no clock. */
int mo_router_count_tx(mo_router_t *r, const char *name, int rc,
                       unsigned long long latency_us);

/* Records one receive in the named slot (cumulative + window rx).
 * Returns 0, or -1 when the name is not registered. */
int mo_router_count_rx(mo_router_t *r, const char *name);

/* Resets the window accumulators + latency ring; window_start_us = now_us. */
void mo_router_reset_window(mo_router_t *r, unsigned long long now_us);

/* p50/p99 (µs) over the slot's latency ring; empty ring -> 0/0. Sorts a
 * copy — the ring is untouched. Percentile indices: p50 = sorted[n/2],
 * p99 = sorted[min(n-1, 99*n/100)] (0-based, n = samples kept). */
void mo_router_percentiles(const mo_router_slot_t *s,
                           unsigned long long *p50_us,
                           unsigned long long *p99_us);

/* Stable interaction-type names for the decide record (SIEM keys on these):
 * "SEND", "SUBMIT", "REQUEST", "INVOKE", "PROGRESS", "PUBSUB"; anything
 * else (including an unset message field) -> "UNKNOWN". */
const char *mo_router_interaction_name(int interaction_type);

/* --- config loading (B-042: policy + reporting window) -------------------- */

/* Parses router-config JSON text for reporting.stats_window_sec. Missing
 * section/key, wrong type or a non-positive value -> *out_sec =
 * MO_ROUTER_WINDOW_DEFAULT_SEC. Never fails; err (may be NULL) is unused
 * here — a bad window is a default, not a load error (the policy loader
 * already rejects malformed configs). */
void mo_router_parse_window(const char *json_text,
                            unsigned long long *out_sec);

/* Loads a router config file: policy via mo_policy_config_load_json (its
 * contract holds: failure leaves cfg at defaults + an explanation in err)
 * and reporting.stats_window_sec via parse_window. MO_ROUTER_WINDOW_SEC
 * (decimal, > 0) overrides the file value. A missing file is NOT an error:
 * cfg keeps its current content (callers pre-fill defaults), the window
 * stays default, and 0 is returned. Returns 0 on success, -1 when the file
 * exists but cannot be read/parsed (err explains, may be NULL). */
int mo_router_load_config(const char *path, mo_policy_config_t *cfg,
                          unsigned long long *window_sec, char *err,
                          size_t errlen);

/* --- runtime glue (mo_router_emit.c; proven live, not unit-tested) ------- */

/* The send-path note: the backend calls this from its binding after a send
 * attempt, with the measured transport latency and result. Decides via the
 * policy engine (health from the windowed counters), emits one
 * `mo.routing.decide` record (backend = what actually carried the message,
 * policy_backend = what the engine chose — they diverge when the process
 * only registers one backend, MO_ROUTER.md §5), counts the real tx (and an
 * error on failure), mirrors into mo_backend_t.stats, and ticks the window
 * (an expired window emits one `mo.routing.stats` per registered backend).
 * r NULL / not inited / unknown name -> no-op. */
void mo_router_note_tx(mo_router_t *r, const char *backend_name,
                       mal_message_t *msg, int send_rc,
                       unsigned long long latency_us);

/* The receive-path note: counts the real rx and ticks the window.
 * r NULL / not inited / unknown name -> no-op. */
void mo_router_note_rx(mo_router_t *r, const char *backend_name);

/* Emits the final (partial) window when any slot carried traffic; called at
 * shut-down before the log sinks flush. No-op when nothing was counted. */
void mo_router_flush(mo_router_t *r);

#ifdef __cplusplus
}
#endif

#endif /* MO_ROUTER_H_INCLUDED */