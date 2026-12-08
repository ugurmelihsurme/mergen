/*
 * mo_router_emit — B-042 (REQ-REP-01): runtime glue of the reporting layer.
 *
 * The process singleton the backend binding hooks note through, the
 * note_tx / note_rx send-path hooks, record emission (mo.routing.decide per
 * message, mo.routing.stats per window) and window ticking. Everything
 * transport- and clock-facing lives here so the pure core (mo_router.c)
 * stays unit-testable in every configuration.
 *
 * Emission rules (docs/MO_LOG.md §7, ARCHITECTURE.md "Raporlama şeması"):
 *   - counting happens ALWAYS (the counters are the deliverable); emission
 *     is guarded by mo_log_enabled, so a logging-less build still counts;
 *   - the decide record carries backend (what actually carried the message)
 *     AND policy_backend (what the engine chose) — they diverge when the
 *     process registers only one backend (docs/MO_ROUTER.md §5);
 *   - window_start_us == 0 means "not started yet": the first note opens
 *     the window instead of emitting a bogus first record.
 *
 * MIT — mo_dds_app
 */
#include "momaldds/mo_router.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "momaldds/backend_ops.h"
#include "momaldds/mo_log.h"
#include "mal_message.h"

static mo_router_t *g_router; /* set once at start-up, before actors run */

void mo_router_set_instance(mo_router_t *r) { g_router = r; }

mo_router_t *mo_router_instance(void) { return g_router; }

static unsigned long long now_us(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long long)ts.tv_sec * 1000000ull +
         (unsigned long long)(ts.tv_nsec / 1000);
}

/* One mo.routing.stats record for the window that just closed, then reset.
 * Caller holds r->lock. */
static void emit_stats_and_reset(mo_router_t *r, unsigned long long now) {
  int log_on = mo_log_enabled(MO_LOG_INFO);
  for (size_t i = 0; i < r->n_slots; ++i) {
    mo_router_slot_t *s = &r->slots[i];
    unsigned long long p50 = 0, p99 = 0;
    char buf[9][32];
    mo_log_field_t fields[9];
    size_t n = 0;

    mo_router_percentiles(s, &p50, &p99);
    const mo_policy_health_t *h = NULL; /* state: same maths as health() */
    double rate = s->win_tx ? (double)s->win_errors / (double)s->win_tx : 0.0;
    int healthy = !r->cfg.fallback_enabled ||
                  rate < r->cfg.error_rate_threshold;
    (void)h;

    if (log_on) {
      snprintf(buf[0], sizeof buf[0], "%llu", (unsigned long long)s->win_tx);
      snprintf(buf[1], sizeof buf[1], "%llu", (unsigned long long)s->win_rx);
      snprintf(buf[2], sizeof buf[2], "%llu", (unsigned long long)s->win_errors);
      snprintf(buf[3], sizeof buf[3], "%llu", p50);
      snprintf(buf[4], sizeof buf[4], "%llu", p99);
      snprintf(buf[5], sizeof buf[5], "%llu",
               (unsigned long long)s->win_fallback);
      snprintf(buf[6], sizeof buf[6], "%llu", r->window_sec);

      fields[n].key = "backend";
      fields[n].value = s->name;
      n++;
      fields[n].key = "state";
      fields[n].value = healthy ? "healthy" : "degraded";
      n++;
      fields[n].key = "tx";
      fields[n].value = buf[0];
      n++;
      fields[n].key = "rx";
      fields[n].value = buf[1];
      n++;
      fields[n].key = "errors";
      fields[n].value = buf[2];
      n++;
      fields[n].key = "p50_us";
      fields[n].value = buf[3];
      n++;
      fields[n].key = "p99_us";
      fields[n].value = buf[4];
      n++;
      fields[n].key = "fallback_events";
      fields[n].value = buf[5];
      n++;
      fields[n].key = "window_sec";
      fields[n].value = buf[6];
      n++;
      mo_log_write_fields(MO_LOG_INFO, "mo.routing.stats", fields, n,
                          "backend %s: window closed", s->name);
    }
  }
  mo_router_reset_window(r, now);
}

/* First note of a process opens the window; later notes tick it. Caller
 * holds r->lock. */
static void tick_window(mo_router_t *r) {
  unsigned long long now = now_us();
  if (r->window_start_us == 0) {
    r->window_start_us = now;
    return;
  }
  if (mo_router_window_expired(r, now))
    emit_stats_and_reset(r, now);
}

void mo_router_note_tx(mo_router_t *r, const char *backend_name,
                       mal_message_t *msg, int send_rc,
                       unsigned long long latency_us) {
  if (!r || !r->inited || !backend_name)
    return;
  pthread_mutex_lock(&r->lock);

  int idx = mo_router_find_slot(r, backend_name);
  if (idx < 0) {
    pthread_mutex_unlock(&r->lock);
    return;
  }
  mo_router_slot_t *s = &r->slots[idx];

  /* Policy decision for this message (health from the windowed counters). */
  mo_policy_request_t req;
  mo_router_request_from_message(msg, &req);
  mo_policy_health_t health[MO_POLICY_BACKENDS_MAX];
  size_t nh = mo_router_health(r, health, MO_POLICY_BACKENDS_MAX);
  mo_policy_decision_t dec;
  int drc = mo_policy_decide(&r->cfg, &req, health, nh, &dec);

  /* Real counters — always, logging or not. */
  mo_router_count_tx(r, backend_name, send_rc, latency_us);
  if (send_rc == 0)
    mo_backend_record_tx(s->backend);
  else
    mo_backend_record_error(s->backend, 1);

  /* decide record: backend = what carried it, policy_backend = what the
   * engine chose. "" from an unavailable decision is logged as "none". */
  if (mo_log_enabled(send_rc == 0 && drc == 0 ? MO_LOG_INFO : MO_LOG_ERR)) {
    char buf[12][40];
    mo_log_field_t fields[14];
    size_t n = 0;
    long msg_id = msg ? (long)mal_message_get_transaction_id(msg) : 0;

    snprintf(buf[0], sizeof buf[0], "%llu", req.size_bytes);
    snprintf(buf[1], sizeof buf[1], "%d", req.area);
    snprintf(buf[2], sizeof buf[2], "%d", req.service);
    snprintf(buf[3], sizeof buf[3], "%d", req.operation);
    snprintf(buf[4], sizeof buf[4], "%d", req.qos_level);
    snprintf(buf[5], sizeof buf[5], "%ld", msg_id);
    snprintf(buf[6], sizeof buf[6], "%llu", latency_us);

    fields[n].key = "backend";
    fields[n].value = s->name;
    n++;
    fields[n].key = "policy_backend";
    fields[n].value = dec.backend[0] ? dec.backend : "none";
    n++;
    fields[n].key = "decision";
    fields[n].value = dec.decision ? dec.decision : "unavailable";
    n++;
    fields[n].key = "reason";
    fields[n].value = dec.reason;
    n++;
    fields[n].key = "fell_back";
    fields[n].value = dec.fell_back ? "1" : "0";
    n++;
    fields[n].key = "size_bytes";
    fields[n].value = buf[0];
    n++;
    fields[n].key = "area";
    fields[n].value = buf[1];
    n++;
    fields[n].key = "service";
    fields[n].value = buf[2];
    n++;
    fields[n].key = "operation";
    fields[n].value = buf[3];
    n++;
    fields[n].key = "qos";
    fields[n].value = buf[4];
    n++;
    fields[n].key = "interaction";
    fields[n].value =
        mo_router_interaction_name(msg ? (int)mal_message_get_interaction_type(msg)
                                       : -1);
    n++;
    fields[n].key = "msg_id";
    fields[n].value = buf[5];
    n++;
    fields[n].key = "latency_us";
    fields[n].value = buf[6];
    n++;
    fields[n].key = "status";
    fields[n].value = send_rc == 0 ? "ok" : "failed";
    n++;
    mo_log_write_fields(send_rc == 0 && drc == 0 ? MO_LOG_INFO : MO_LOG_ERR,
                        "mo.routing.decide", fields, n,
                        "%s message on %s (%s)",
                        send_rc == 0 ? "sent" : "send failed", s->name,
                        dec.decision ? dec.decision : "unavailable");
  }

  tick_window(r);
  pthread_mutex_unlock(&r->lock);
}

void mo_router_note_rx(mo_router_t *r, const char *backend_name) {
  if (!r || !r->inited || !backend_name)
    return;
  pthread_mutex_lock(&r->lock);
  int idx = mo_router_find_slot(r, backend_name);
  if (idx < 0) {
    pthread_mutex_unlock(&r->lock);
    return;
  }
  mo_router_count_rx(r, backend_name);
  mo_backend_record_rx(r->slots[idx].backend);
  tick_window(r);
  pthread_mutex_unlock(&r->lock);
}

void mo_router_flush(mo_router_t *r) {
  if (!r || !r->inited)
    return;
  pthread_mutex_lock(&r->lock);
  /* Emit the final PARTIAL window only when it holds something: a window
   * already closed by a tick is not re-emitted at shut-down. */
  int partial = 0;
  for (size_t i = 0; i < r->n_slots; ++i) {
    const mo_router_slot_t *s = &r->slots[i];
    if (s->win_tx || s->win_rx || s->win_errors || s->win_fallback ||
        s->lat_n)
      partial = 1;
  }
  if (partial && r->window_start_us != 0)
    emit_stats_and_reset(r, now_us());
  pthread_mutex_unlock(&r->lock);
}