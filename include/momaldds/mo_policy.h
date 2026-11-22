/*
 * mo_policy — routing decision engine (B-041 / REQ-FUNC-05).
 *
 * Decides which transport backend ("zmq", "cyclone", "fastdds") carries a MAL
 * message. Pure logic: no transport, no allocation, no JSON — the unit tests
 * (tests/test_policy.cpp) pin the behaviour, and the config loader
 * (mo_policy_config_load_json, maldds/mo_policy_config.c) is only an adapter
 * that fills the structs from config/mo_dds_router.json.
 *
 * Decision signals, in priority order (ARCHITECTURE.md "Policy Engine"):
 *   1. override        the request itself names a backend (escape hatch)
 *   2. type_rule       first matching area/service/operation rule
 *   3. size_threshold  size_bytes <= threshold ? prefer_small : prefer_large
 *   4. qos             QoS level 3 (acknowledged) needs a capable backend
 *   5. fallback        chosen backend disabled/unhealthy -> another one
 *
 * mo_policy_decision.decision is a stable id (SIEMs key on it); the human text
 * lives in `reason`. Deciding never fails: when nothing can carry the message
 * the decision is MO_POLICY_DECISION_UNAVAILABLE and the return value is -1.
 *
 * MIT — mo_dds_app
 */
#ifndef MO_POLICY_H_INCLUDED
#define MO_POLICY_H_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h> /* size_t */

/* Longest backend name we store ("fastdds" fits with room to grow). */
#define MO_POLICY_NAME_MAX 16
/* Longest rule reason we store (also used for loader error text). */
#define MO_POLICY_REASON_MAX 48
/* Fixed tables: a router config beyond these is rejected, not truncated
 * silently — an operator must see that a rule did not make it in. */
#define MO_POLICY_BACKENDS_MAX 8
#define MO_POLICY_RULES_MAX 16

/* Wildcard for area/service/operation and "unknown" for qos_level. */
#define MO_POLICY_ANY (-1)

/* Stable decision ids — the value a SIEM saved search filters on. */
#define MO_POLICY_DECISION_OVERRIDE "override"
#define MO_POLICY_DECISION_TYPE_RULE "type_rule"
#define MO_POLICY_DECISION_SIZE_THRESHOLD "size_threshold"
#define MO_POLICY_DECISION_QOS "qos"
#define MO_POLICY_DECISION_FALLBACK "fallback"
#define MO_POLICY_DECISION_UNAVAILABLE "unavailable"

/* One routable backend. `supports_qos3` is a capability flag: QoS level 3
 * (acknowledged delivery) can only ride a backend that can confirm receipt. */
typedef struct mo_policy_backend {
  char name[MO_POLICY_NAME_MAX];
  int enabled;        /* 0 = configured off; never routed to            */
  int supports_qos3;  /* 1 = can carry QoS level 3 (ack) interactions   */
} mo_policy_backend_t;

/* area/service/operation rule; MO_POLICY_ANY matches anything. `reason` is the
 * operator-facing note from the config ("pdu-bind-large-blob"), echoed into
 * decision records so a routing change can be traced back to its rule. */
typedef struct mo_policy_rule {
  int area;
  int service;
  int operation;
  char backend[MO_POLICY_NAME_MAX];
  char reason[MO_POLICY_REASON_MAX];
} mo_policy_rule_t;

typedef struct mo_policy_config {
  mo_policy_backend_t backends[MO_POLICY_BACKENDS_MAX];
  size_t n_backends;
  size_t size_threshold_bytes;  /* small/large boundary (default 8192)     */
  char prefer_small[MO_POLICY_NAME_MAX];
  char prefer_large[MO_POLICY_NAME_MAX];
  mo_policy_rule_t rules[MO_POLICY_RULES_MAX];
  size_t n_rules;
  int fallback_enabled;         /* 0 = never reroute for health            */
  double error_rate_threshold;  /* backend is unhealthy at/above this rate */
} mo_policy_config_t;

/* Backends: zmq (always), cyclone, fastdds — all enabled, QoS3 on zmq and
 * fastdds, 8 KiB threshold, small->cyclone, large->fastdds, fallback on.
 * Kept in sync with config/mo_dds_router.json. */
void mo_policy_config_default(mo_policy_config_t *cfg);

/* Index of the backend named `name`, or -1. NULL-safe. */
int mo_policy_backend_find(const mo_policy_config_t *cfg, const char *name);

/* The message being routed. Pointer members may be NULL (unknown). */
typedef struct mo_policy_request {
  const char *override_backend; /* request-level escape hatch, NULL = none */
  int area;                     /* CCSDS area, MO_POLICY_ANY = unknown     */
  int service;                  /* CCSDS service, MO_POLICY_ANY = unknown  */
  int operation;                /* CCSDS operation, MO_POLICY_ANY = unknown*/
  unsigned long long size_bytes;/* encoded MAL message size                */
  int qos_level;                /* 0..3, MO_POLICY_ANY = unknown           */
} mo_policy_request_t;

/* Live health snapshot; produced by the runtime, not the config file.
 * A backend absent from the table is assumed healthy (only enabled matters). */
typedef struct mo_policy_health {
  const char *name;
  int healthy;          /* 0 = errors/timeouts observed                    */
  double error_rate;    /* windowed error rate in [0,1]                    */
} mo_policy_health_t;

/* The decision. `decision` points at one of the MO_POLICY_DECISION_* literals
 * (static storage); `reason` carries the matching rule's note, else "". */
typedef struct mo_policy_decision {
  char backend[MO_POLICY_NAME_MAX]; /* "" only when unavailable            */
  const char *decision;
  char reason[MO_POLICY_REASON_MAX];
  int fell_back; /* 1 = first choice was unavailable and another was used  */
} mo_policy_decision_t;

/* Applies the policy. `health` may be NULL (all healthy). Returns 0 when a
 * backend was chosen, -1 when nothing available (decision is then
 * MO_POLICY_DECISION_UNAVAILABLE with an empty backend). */
int mo_policy_decide(const mo_policy_config_t *cfg,
                     const mo_policy_request_t *req,
                     const mo_policy_health_t *health, size_t n_health,
                     mo_policy_decision_t *out);

/* --- config file adapter (maldds/mo_policy_config.c) ---------------------
 * Parses config/mo_dds_router.json text (schema: ARCHITECTURE.md). On failure
 * returns -1, leaves `cfg` at defaults, and writes a one-line, non-empty
 * explanation into `err` ("type_rules[2].backend: expected a string"). err
 * may be NULL; errlen bounds the write. Unknown keys are ignored so a newer
 * config still loads; known keys with the wrong type are rejected. */
int mo_policy_config_load_json(const char *text, mo_policy_config_t *cfg,
                               char *err, size_t errlen);

/* Reads `path` and parses it; same contract as load_json plus open/read
 * errors. The file may be at most 256 KiB (a router config is a few hundred
 * bytes; a multi-megabyte file is a wrong path, not a config). */
int mo_policy_config_load_file(const char *path, mo_policy_config_t *cfg,
                               char *err, size_t errlen);

#ifdef __cplusplus
}
#endif

#endif /* MO_POLICY_H_INCLUDED */
