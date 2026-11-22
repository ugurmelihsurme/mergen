/*
 * mo_policy — routing decision engine (B-041 / REQ-FUNC-05).
 *
 * Pure logic over caller-owned structs: no allocation, no transport, no JSON.
 * The priority chain mirrors ARCHITECTURE.md "Policy Engine": override,
 * type rule, size threshold, QoS capability, health/fallback. Every step only
 * proposes a backend; `usable()` has the last word, so a proposal that points
 * at a configured-off or (with fallback enabled) failing transport is never
 * obeyed silently.
 *
 * MIT — mo_dds_app
 */
#include "momaldds/mo_policy.h"

#include <stdio.h>
#include <string.h>

/* --- small helpers ------------------------------------------------------- */

static void copy_name(char *dst, const char *src) {
  snprintf(dst, MO_POLICY_NAME_MAX, "%s", src ? src : "");
}

static int names_equal(const char *a, const char *b) {
  return a && b && strcmp(a, b) == 0;
}

void mo_policy_config_default(mo_policy_config_t *cfg) {
  if (!cfg)
    return;
  memset(cfg, 0, sizeof(*cfg));

  copy_name(cfg->backends[0].name, "cyclone");
  cfg->backends[0].enabled = 1;
  cfg->backends[0].supports_qos3 = 0; /* best-effort pubsub only */
  copy_name(cfg->backends[1].name, "fastdds");
  cfg->backends[1].enabled = 1;
  cfg->backends[1].supports_qos3 = 1; /* reliable + ack */
  copy_name(cfg->backends[2].name, "zmq");
  cfg->backends[2].enabled = 1;
  cfg->backends[2].supports_qos3 = 1; /* request/response over PTP */
  cfg->n_backends = 3;

  cfg->size_threshold_bytes = 8192;
  copy_name(cfg->prefer_small, "cyclone");
  copy_name(cfg->prefer_large, "fastdds");

  cfg->fallback_enabled = 1;
  cfg->error_rate_threshold = 0.1;
}

int mo_policy_backend_find(const mo_policy_config_t *cfg, const char *name) {
  size_t i;

  if (!cfg || !name || !*name)
    return -1;
  for (i = 0; i < cfg->n_backends; i++)
    if (strcmp(cfg->backends[i].name, name) == 0)
      return (int)i;
  return -1;
}

static const mo_policy_backend_t *backend(const mo_policy_config_t *cfg,
                                          const char *name) {
  int i = mo_policy_backend_find(cfg, name);
  return i < 0 ? NULL : &cfg->backends[i];
}

static const mo_policy_health_t *health_of(const mo_policy_health_t *health,
                                           size_t n, const char *name) {
  size_t i;
  for (i = 0; health && i < n; i++)
    if (names_equal(health[i].name, name))
      return &health[i];
  return NULL;
}

/* A backend with no health entry is assumed fine: only configured backends
 * report, and a missing report must not ground the whole router. */
static int is_healthy(const mo_policy_config_t *cfg,
                      const mo_policy_health_t *health, size_t n,
                      const char *name) {
  const mo_policy_health_t *h = health_of(health, n, name);
  if (!h)
    return 1;
  if (!h->healthy)
    return 0;
  return h->error_rate < cfg->error_rate_threshold;
}

/* The single availability predicate every step defers to. `enabled` is config
 * and always enforced; health only reroutes traffic when fallback is on. */
static int usable(const mo_policy_config_t *cfg,
                  const mo_policy_health_t *health, size_t n,
                  const char *name) {
  const mo_policy_backend_t *be = backend(cfg, name);
  if (!be || !be->enabled)
    return 0;
  if (cfg->fallback_enabled && !is_healthy(cfg, health, n, name))
    return 0;
  return 1;
}

/* First usable backend in config order. */
static const char *first_usable(const mo_policy_config_t *cfg,
                                const mo_policy_health_t *health, size_t n) {
  size_t i;
  for (i = 0; i < cfg->n_backends; i++)
    if (usable(cfg, health, n, cfg->backends[i].name))
      return cfg->backends[i].name;
  return NULL;
}

/* Wildcards live on the rule side only: a rule naming area 1 does not match a
 * request whose area is unknown (MO_POLICY_ANY). */
static int rule_matches(const mo_policy_rule_t *rule,
                        const mo_policy_request_t *req) {
  if (rule->area != MO_POLICY_ANY && rule->area != req->area)
    return 0;
  if (rule->service != MO_POLICY_ANY && rule->service != req->service)
    return 0;
  if (rule->operation != MO_POLICY_ANY && rule->operation != req->operation)
    return 0;
  return 1;
}

/* --- the decision -------------------------------------------------------- */

int mo_policy_decide(const mo_policy_config_t *cfg,
                     const mo_policy_request_t *req_in,
                     const mo_policy_health_t *health, size_t n_health,
                     mo_policy_decision_t *out) {
  mo_policy_request_t empty_req;
  const mo_policy_request_t *req = req_in;
  const char *cand = NULL;
  const char *decision = MO_POLICY_DECISION_SIZE_THRESHOLD;
  const char *reason = "";
  int fell_back = 0;

  if (!out)
    return -1;
  memset(out, 0, sizeof(*out));
  out->decision = MO_POLICY_DECISION_UNAVAILABLE;

  if (!cfg || cfg->n_backends == 0)
    return -1;
  if (!req) { /* NULL request: unknown everything, zero size */
    memset(&empty_req, 0, sizeof(empty_req));
    empty_req.area = MO_POLICY_ANY;
    empty_req.service = MO_POLICY_ANY;
    empty_req.operation = MO_POLICY_ANY;
    empty_req.qos_level = MO_POLICY_ANY;
    req = &empty_req;
  }

  /* 1. explicit override — an escape hatch, so it only applies when it can
   *    actually be honoured; otherwise the normal policy takes over. */
  if (req->override_backend && *req->override_backend &&
      strcmp(req->override_backend, "auto") != 0 &&
      usable(cfg, health, n_health, req->override_backend)) {
    cand = req->override_backend;
    decision = MO_POLICY_DECISION_OVERRIDE;
  }

  /* 2. type rules — first match whose backend can serve the message. */
  if (!cand) {
    size_t i;
    for (i = 0; i < cfg->n_rules; i++) {
      const mo_policy_rule_t *r = &cfg->rules[i];
      if (rule_matches(r, req) && usable(cfg, health, n_health, r->backend)) {
        cand = r->backend;
        decision = MO_POLICY_DECISION_TYPE_RULE;
        reason = r->reason;
        break;
      }
    }
  }

  /* 3. size threshold — the default signal. */
  if (!cand) {
    cand = req->size_bytes <= cfg->size_threshold_bytes ? cfg->prefer_small
                                                        : cfg->prefer_large;
    decision = MO_POLICY_DECISION_SIZE_THRESHOLD;
  }

  /* 4. QoS capability. An acknowledged interaction (level 3) must not be
   *    handed to a best-effort transport; when nothing can ack, refusing the
   *    message is the honest answer — silently downgrading QoS is not. */
  if (req->qos_level != MO_POLICY_ANY && req->qos_level >= 3) {
    const mo_policy_backend_t *be = backend(cfg, cand);
    if (!be || !be->supports_qos3) {
      const char *capable = NULL;
      size_t i;
      for (i = 0; i < cfg->n_backends; i++) {
        const mo_policy_backend_t *b = &cfg->backends[i];
        if (b->supports_qos3 && usable(cfg, health, n_health, b->name)) {
          capable = b->name;
          break;
        }
      }
      if (!capable) {
        snprintf(out->reason, MO_POLICY_REASON_MAX,
                 "no backend supports QoS level %d", req->qos_level);
        return -1;
      }
      cand = capable;
      decision = MO_POLICY_DECISION_QOS;
      reason = "";
    }
  }

  /* 5. availability / fallback. A candidate that cannot serve (configured off,
   *    or failing with fallback on) is replaced: the opposite size preference
   *    first, then any usable backend in config order. */
  if (!usable(cfg, health, n_health, cand)) {
    const char *alt = names_equal(cand, cfg->prefer_small) ? cfg->prefer_large
                                                           : cfg->prefer_small;
    const char *next = NULL;
    if (usable(cfg, health, n_health, alt))
      next = alt;
    else
      next = first_usable(cfg, health, n_health);
    if (!next) {
      snprintf(out->reason, MO_POLICY_REASON_MAX,
               "no backend available for %s", cand);
      return -1;
    }
    cand = next;
    decision = MO_POLICY_DECISION_FALLBACK;
    reason = "preferred backend unavailable";
    fell_back = 1;
  }

  copy_name(out->backend, cand);
  out->decision = decision;
  snprintf(out->reason, MO_POLICY_REASON_MAX, "%s", reason);
  out->fell_back = fell_back;
  return 0;
}
