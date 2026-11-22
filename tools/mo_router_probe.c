/*
 * mo_router_probe — ask the routing policy what it would do (B-041).
 *
 * Operator tool, and the only runtime user of mo_policy_config_load_file():
 * it loads config/mo_dds_router.json, runs one decision and prints it. Two
 * jobs make it worth a binary instead of only unit tests:
 *   - it proves the *file* parses (the tests only parse text), and
 *   - it emits the same `mo.routing.decide` record the router will emit per
 *     message (B-042), so a SIEM dashboard can be built and checked before the
 *     real routing path exists.
 *
 * Exit codes are script-friendly: 0 routed, 2 bad config/usage, 3 refused.
 *
 * MIT — mo_dds_app
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "momaldds/mo_log.h"
#include "momaldds/mo_policy.h"

#define MAX_HEALTH 8

typedef struct health_entry {
  char name[MO_POLICY_NAME_MAX];
  double error_rate;
} health_entry_t;

static void usage(const char *argv0) {
  fprintf(stderr,
          "usage: %s [options]\n"
          "  --config PATH        router config (default: config/mo_dds_router.json)\n"
          "  --size BYTES         encoded message size (default 0)\n"
          "  --area N --service N --operation N   CCSDS triple (default: any)\n"
          "  --qos N              QoS level 0..3 (default: any)\n"
          "  --backend NAME       request-level override, or \"auto\"\n"
          "  --unhealthy NAME[:R] treat NAME as failing, error rate R\n"
          "                       (repeatable, max %d; R default 1.0)\n"
          "  --json               always emit the mo.routing.decide record\n"
          "\n"
          "exit: 0 routed, 2 bad config/usage, 3 refused by policy\n"
          "log:  MO_LOG_* environment variables apply (docs/MO_LOG.md)\n",
          argv0, MAX_HEALTH);
}

/* "name" or "name:0.2" -> a failing backend. Returns 0 on success. */
static int parse_health(const char *arg, health_entry_t *out) {
  const char *colon = strchr(arg, ':');
  size_t n = colon ? (size_t)(colon - arg) : strlen(arg);

  if (n == 0 || n >= sizeof(out->name))
    return -1;
  memcpy(out->name, arg, n);
  out->name[n] = '\0';
  out->error_rate = 1.0;
  if (colon) {
    char *end = NULL;
    out->error_rate = strtod(colon + 1, &end);
    if (!end || *end || out->error_rate < 0.0 || out->error_rate > 1.0)
      return -1;
  }
  return 0;
}

/* Fields are strings on the log API; MO_POLICY_ANY prints as "any" so a SIEM
 * sees the same word an operator types. */
static const char *fmt_int(char *buf, size_t cap, int v, int any_as) {
  if (v == any_as)
    return "any";
  snprintf(buf, cap, "%d", v);
  return buf;
}

static const char *fmt_ull(char *buf, size_t cap, unsigned long long v) {
  snprintf(buf, cap, "%llu", v);
  return buf;
}

int main(int argc, char **argv) {
  const char *config_path = "config/mo_dds_router.json";
  mo_policy_request_t req;
  mo_policy_config_t cfg;
  mo_policy_decision_t decision;
  mo_policy_health_t health[MAX_HEALTH];
  health_entry_t entries[MAX_HEALTH];
  size_t n_entries = 0;
  char err[256] = "";
  int want_json = 0;
  int rc;
  int i;

  memset(&req, 0, sizeof(req));
  req.area = MO_POLICY_ANY;
  req.service = MO_POLICY_ANY;
  req.operation = MO_POLICY_ANY;
  req.qos_level = MO_POLICY_ANY;

  for (i = 1; i < argc; i++) {
    const char *a = argv[i];
    const char *v = (i + 1 < argc) ? argv[i + 1] : NULL;

    if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
      usage(argv[0]);
      return 2;
    }
#define MO_OPT(flag, lvalue, expression)                                       \
  else if (!strcmp(a, flag)) {                                                 \
    if (!v) {                                                                  \
      fprintf(stderr, "%s needs a value\n", flag);                             \
      return 2;                                                                \
    }                                                                          \
    lvalue = (expression);                                                     \
    i++;                                                                       \
  }
    MO_OPT("--config", config_path, v)
    MO_OPT("--size", req.size_bytes, strtoull(v, NULL, 10))
    MO_OPT("--area", req.area, atoi(v))
    MO_OPT("--service", req.service, atoi(v))
    MO_OPT("--operation", req.operation, atoi(v))
    MO_OPT("--qos", req.qos_level, atoi(v))
    MO_OPT("--backend", req.override_backend, v)
#undef MO_OPT
    else if (!strcmp(a, "--json")) {
      want_json = 1;
    }
    else if (!strcmp(a, "--unhealthy")) {
      if (!v || n_entries >= MAX_HEALTH ||
          parse_health(v, &entries[n_entries]) != 0) {
        fprintf(stderr, "--unhealthy needs NAME[:0..1] (max %d entries)\n",
                MAX_HEALTH);
        return 2;
      }
      health[n_entries].name = entries[n_entries].name;
      health[n_entries].healthy = 0;
      health[n_entries].error_rate = entries[n_entries].error_rate;
      n_entries++;
      i++;
    }
    else {
      fprintf(stderr, "unknown option: %s\n", a);
      usage(argv[0]);
      return 2;
    }
  }

  if (mo_policy_config_load_file(config_path, &cfg, err, sizeof(err)) != 0) {
    fprintf(stderr, "config %s: %s\n", config_path, err);
    return 2;
  }

  if (mo_log_init_env("mo_router_probe") != 0)
    fprintf(stderr, "mo_router_probe: logging unavailable, continuing\n");

  rc = mo_policy_decide(&cfg, &req, health, n_entries, &decision);

  printf("backend=%s decision=%s reason=%s fell_back=%d size=%llu\n",
         decision.backend[0] ? decision.backend : "-", decision.decision,
         decision.reason[0] ? decision.reason : "-", decision.fell_back,
         req.size_bytes);

  if (want_json || mo_log_enabled(MO_LOG_INFO)) {
    char size[24], area[16], service[16], operation[16], qos[16], fb[8];
    snprintf(fb, sizeof(fb), "%d", decision.fell_back);
    const mo_log_field_t f[] = {
        {"backend", decision.backend[0] ? decision.backend : "-"},
        {"decision", decision.decision},
        {"reason", decision.reason[0] ? decision.reason : "-"},
        {"size_bytes", fmt_ull(size, sizeof(size), req.size_bytes)},
        {"area", fmt_int(area, sizeof(area), req.area, MO_POLICY_ANY)},
        {"service", fmt_int(service, sizeof(service), req.service, MO_POLICY_ANY)},
        {"operation", fmt_int(operation, sizeof(operation), req.operation, MO_POLICY_ANY)},
        {"qos", fmt_int(qos, sizeof(qos), req.qos_level, MO_POLICY_ANY)},
        {"override", req.override_backend ? req.override_backend : "-"},
        {"fell_back", fb}};
    mo_log_write_fields(rc == 0 ? MO_LOG_INFO : MO_LOG_WARNING,
                        "mo.routing.decide", f, sizeof(f) / sizeof(f[0]),
                        "policy chose %s (%s)",
                        decision.backend[0] ? decision.backend : "nothing",
                        decision.decision);
  }

  if (mo_log_enabled(MO_LOG_DEBUG))
    mo_log_write(MO_LOG_DEBUG, "mo.routing.probe",
                 "config %s: %zu backends, %zu rules, threshold %zu B",
                 config_path, cfg.n_backends, cfg.n_rules,
                 cfg.size_threshold_bytes);

  mo_log_shutdown();
  return rc == 0 ? 0 : 3;
}
