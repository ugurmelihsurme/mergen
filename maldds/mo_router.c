/*
 * mo_router — B-042 (REQ-REP-01): pure core of the runtime reporting layer.
 *
 * Slots, real counters, window maths, percentiles, config parsing. No
 * transport, no logging, no clock reads — the runtime glue (singleton,
 * note_tx/note_rx, record emission, window ticking) lives in
 * mo_router_emit.c and is proven live by scripts/check_routing.sh.
 *
 * Contract: tests/test_router.cpp (TDD, red-first). Pure means callers
 * serialise — the emit layer holds mo_router.lock around every call.
 *
 * MIT — mo_dds_app
 */
#include "momaldds/mo_router.h"

#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Same cap as the policy loader (mo_policy_config.c): a router config is
 * kilobytes; 256 KiB is generous and bounds the static buffer. */
#define MO_ROUTER_CONFIG_MAX (256u * 1024u)

void mo_router_init(mo_router_t *r, const mo_policy_config_t *cfg,
                    unsigned long long window_sec) {
  if (!r)
    return;
  memset(r, 0, sizeof *r);
  if (cfg)
    r->cfg = *cfg;
  else
    mo_policy_config_default(&r->cfg);
  r->window_sec = window_sec ? window_sec : MO_ROUTER_WINDOW_DEFAULT_SEC;
  pthread_mutex_init(&r->lock, NULL);
  r->inited = 1;
}

void mo_router_shutdown(mo_router_t *r) {
  if (!r || !r->inited)
    return;
  pthread_mutex_destroy(&r->lock);
  r->inited = 0;
}

void mo_router_add_backend(mo_router_t *r, const char *name,
                           struct mo_backend *backend) {
  if (!r || !r->inited || !name || !name[0])
    return;
  if (strlen(name) >= MO_POLICY_NAME_MAX)
    return; /* a policy name must fit; never truncate into a collision */
  if (mo_router_find_slot(r, name) >= 0)
    return; /* first wins */
  if (r->n_slots >= MO_POLICY_BACKENDS_MAX)
    return;
  mo_router_slot_t *s = &r->slots[r->n_slots];
  memset(s, 0, sizeof *s);
  snprintf(s->name, sizeof s->name, "%s", name);
  s->backend = backend;
  r->n_slots++;
}

int mo_router_find_slot(const mo_router_t *r, const char *name) {
  if (!r || !name)
    return -1;
  for (size_t i = 0; i < r->n_slots; ++i) {
    if (strcmp(r->slots[i].name, name) == 0)
      return (int)i;
  }
  return -1;
}

void mo_router_request_from_message(mal_message_t *msg,
                                    mo_policy_request_t *req) {
  if (!req)
    return;
  req->override_backend = NULL; /* the binding path carries no hatch */
  if (!msg) {
    req->area = req->service = req->operation = req->qos_level =
        MO_POLICY_ANY;
    req->size_bytes = 0;
    return;
  }
  req->area = (int)mal_message_get_service_area(msg);
  req->service = (int)mal_message_get_service(msg);
  req->operation = (int)mal_message_get_operation(msg);
  req->qos_level = (int)mal_message_get_qoslevel(msg);
  /* size_bytes is the body length — the transport header is excluded
   * (documented proxy; the threshold is body-dominated and B-043
   * calibrates with its own measurement tooling). */
  req->size_bytes = (unsigned long long)mal_message_get_body_length(msg);
}

size_t mo_router_health(const mo_router_t *r, mo_policy_health_t *health,
                        size_t max) {
  if (!r || !health || max == 0)
    return 0;
  size_t n = r->n_slots < max ? r->n_slots : max;
  for (size_t i = 0; i < n; ++i) {
    const mo_router_slot_t *s = &r->slots[i];
    /* win_tx counts every send ATTEMPT (failures included — see
     * mo_router_count_tx), so it is the denominator as-is. */
    unsigned long long denom = s->win_tx;
    health[i].name = s->name; /* stable storage: the slot name buffer */
    health[i].error_rate =
        denom ? (double)s->win_errors / (double)denom : 0.0;
    health[i].healthy =
        !r->cfg.fallback_enabled ||
        health[i].error_rate < r->cfg.error_rate_threshold;
  }
  return n;
}

int mo_router_window_expired(const mo_router_t *r,
                             unsigned long long now_us) {
  if (!r || !r->inited)
    return 0;
  /* Unsigned arithmetic: a monotonic-clock wrap is accepted (the delta is
   * still correct across one wrap on any 64-bit clock). */
  return (now_us - r->window_start_us) >= r->window_sec * 1000000ull ? 1 : 0;
}

int mo_router_count_tx(mo_router_t *r, const char *name, int rc,
                       unsigned long long latency_us) {
  if (!r || !r->inited)
    return -1;
  int i = mo_router_find_slot(r, name);
  if (i < 0)
    return -1;
  mo_router_slot_t *s = &r->slots[i];
  s->tx_messages++;
  s->win_tx++;
  if (rc != 0) {
    s->errors++;
    s->win_errors++;
  }
  s->lat[s->lat_head] = latency_us;
  s->lat_head = (s->lat_head + 1) % MO_ROUTER_LAT_RING;
  if (s->lat_n < MO_ROUTER_LAT_RING)
    s->lat_n++;
  return 0;
}

int mo_router_count_rx(mo_router_t *r, const char *name) {
  if (!r || !r->inited)
    return -1;
  int i = mo_router_find_slot(r, name);
  if (i < 0)
    return -1;
  mo_router_slot_t *s = &r->slots[i];
  s->rx_messages++;
  s->win_rx++;
  return 0;
}

void mo_router_reset_window(mo_router_t *r, unsigned long long now_us) {
  if (!r || !r->inited)
    return;
  for (size_t i = 0; i < r->n_slots; ++i) {
    mo_router_slot_t *s = &r->slots[i];
    s->win_tx = s->win_rx = s->win_errors = s->win_fallback = 0;
    s->lat_n = 0;
    s->lat_head = 0;
  }
  r->window_start_us = now_us;
}

static int cmp_ull(const void *a, const void *b) {
  unsigned long long x = *(const unsigned long long *)a;
  unsigned long long y = *(const unsigned long long *)b;
  return (x > y) - (x < y);
}

void mo_router_percentiles(const mo_router_slot_t *s,
                           unsigned long long *p50_us,
                           unsigned long long *p99_us) {
  if (p50_us)
    *p50_us = 0;
  if (p99_us)
    *p99_us = 0;
  if (!s || s->lat_n == 0)
    return;
  unsigned long long scratch[MO_ROUTER_LAT_RING];
  size_t n = s->lat_n;
  memcpy(scratch, s->lat, n * sizeof *scratch);
  qsort(scratch, n, sizeof *scratch, cmp_ull);
  if (p50_us)
    *p50_us = scratch[n / 2];
  size_t i99 = (99 * n) / 100;
  if (i99 > n - 1)
    i99 = n - 1;
  if (p99_us)
    *p99_us = scratch[i99];
}

const char *mo_router_interaction_name(int interaction_type) {
  switch (interaction_type) {
  case MAL_INTERACTIONTYPE_SEND:
    return "SEND";
  case MAL_INTERACTIONTYPE_SUBMIT:
    return "SUBMIT";
  case MAL_INTERACTIONTYPE_REQUEST:
    return "REQUEST";
  case MAL_INTERACTIONTYPE_INVOKE:
    return "INVOKE";
  case MAL_INTERACTIONTYPE_PROGRESS:
    return "PROGRESS";
  case MAL_INTERACTIONTYPE_PUBSUB:
    return "PUBSUB";
  default:
    return "UNKNOWN";
  }
}

void mo_router_parse_window(const char *json_text,
                            unsigned long long *out_sec) {
  unsigned long long win = MO_ROUTER_WINDOW_DEFAULT_SEC;
  if (json_text) {
    cJSON *root = cJSON_Parse(json_text);
    if (root) {
      cJSON *rep = cJSON_GetObjectItemCaseSensitive(root, "reporting");
      cJSON *sec = rep
                      ? cJSON_GetObjectItemCaseSensitive(rep,
                                                         "stats_window_sec")
                      : NULL;
      if (sec && cJSON_IsNumber(sec) && sec->valuedouble > 0)
        win = (unsigned long long)sec->valuedouble;
      cJSON_Delete(root);
    }
  }
  if (out_sec)
    *out_sec = win;
}

int mo_router_load_config(const char *path, mo_policy_config_t *cfg,
                          unsigned long long *window_sec, char *err,
                          size_t errlen) {
  unsigned long long win = MO_ROUTER_WINDOW_DEFAULT_SEC;

  if (path && path[0]) {
    FILE *f = fopen(path, "rb");
    if (f) { /* a missing file is NOT an error: keep cfg + default window */
      static char buf[MO_ROUTER_CONFIG_MAX + 1];
      size_t n = fread(buf, 1, MO_ROUTER_CONFIG_MAX, f);
      int read_err = ferror(f);
      fclose(f);
      buf[n] = '\0';
      if (read_err) {
        if (err && errlen)
          snprintf(err, errlen, "%s: read error", path);
        return -1;
      }
      if (mo_policy_config_load_json(buf, cfg, err, errlen) != 0)
        return -1; /* cfg left at defaults per the loader's contract */
      mo_router_parse_window(buf, &win);
    }
  }

  /* MO_ROUTER_WINDOW_SEC (decimal, > 0) overrides the file value — the
   * live proof (scripts/check_routing.sh) pins a short window this way. */
  const char *env = getenv("MO_ROUTER_WINDOW_SEC");
  if (env && env[0]) {
    char *end = NULL;
    unsigned long long v = strtoull(env, &end, 10);
    if (end && end != env && *end == '\0' && v > 0)
      win = v;
  }

  if (window_sec)
    *window_sec = win;
  return 0;
}