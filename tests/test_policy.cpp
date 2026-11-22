/*
 * Unit tests for mo_policy — the routing decision engine (B-041).
 *
 * Each case is a specification of one signal, in priority order: override,
 * type rule, size threshold, QoS capability, health/fallback. The interesting
 * cases are the interactions (override of a disabled backend, a rule pointing
 * at an unhealthy transport, a size choice that cannot ack), because that is
 * where a router silently misroutes instead of failing loudly.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "momaldds/mo_policy.h"
}

#include <cstdio>
#include <cstring>
#include <string>

namespace {

/* Default config with health-free decisions: tests add only what they mean. */
mo_policy_config_t default_config() {
  mo_policy_config_t cfg;
  mo_policy_config_default(&cfg);
  return cfg;
}

/* A request with every field at its "unknown" value. */
mo_policy_request_t request(unsigned long long size_bytes) {
  mo_policy_request_t req;
  std::memset(&req, 0, sizeof(req));
  req.override_backend = NULL;
  req.area = MO_POLICY_ANY;
  req.service = MO_POLICY_ANY;
  req.operation = MO_POLICY_ANY;
  req.size_bytes = size_bytes;
  req.qos_level = MO_POLICY_ANY;
  return req;
}

mo_policy_decision_t decide(const mo_policy_config_t &cfg,
                            const mo_policy_request_t &req,
                            const mo_policy_health_t *health = NULL,
                            size_t n_health = 0) {
  mo_policy_decision_t out;
  std::memset(&out, 0, sizeof(out));
  mo_policy_decide(&cfg, &req, health, n_health, &out);
  return out;
}

void set_backend(mo_policy_backend_t *be, const char *name, int enabled,
                 int qos3) {
  std::snprintf(be->name, sizeof(be->name), "%s", name);
  be->enabled = enabled;
  be->supports_qos3 = qos3;
}

/* Replace the whole backend table (keeps the call sites readable). */
void only_backends(mo_policy_config_t *cfg, int cyclone, int fastdds, int zmq) {
  cfg->n_backends = 0;
  set_backend(&cfg->backends[cfg->n_backends++], "cyclone", cyclone, 0);
  set_backend(&cfg->backends[cfg->n_backends++], "fastdds", fastdds, 1);
  set_backend(&cfg->backends[cfg->n_backends++], "zmq", zmq, 1);
}

mo_policy_rule_t *add_rule(mo_policy_config_t *cfg, int area, int service,
                           int operation, const char *backend,
                           const char *reason) {
  mo_policy_rule_t *r = &cfg->rules[cfg->n_rules++];
  r->area = area;
  r->service = service;
  r->operation = operation;
  std::snprintf(r->backend, sizeof(r->backend), "%s", backend);
  std::snprintf(r->reason, sizeof(r->reason), "%s", reason);
  return r;
}

} // namespace

TEST_CASE("defaults match the documented router policy", "[policy]") {
  mo_policy_config_t cfg = default_config();

  CHECK(cfg.size_threshold_bytes == 8192u);
  CHECK(std::string(cfg.prefer_small) == "cyclone");
  CHECK(std::string(cfg.prefer_large) == "fastdds");
  CHECK(cfg.n_backends == 3u);
  CHECK(cfg.n_rules == 0u);
  CHECK(cfg.fallback_enabled == 1);
  CHECK(cfg.error_rate_threshold == Approx(0.1));
}

TEST_CASE("mo_policy_backend_find locates backends and tolerates junk",
          "[policy]") {
  mo_policy_config_t cfg = default_config();

  CHECK(mo_policy_backend_find(&cfg, "cyclone") >= 0);
  CHECK(mo_policy_backend_find(&cfg, "fastdds") >= 0);
  CHECK(mo_policy_backend_find(&cfg, "zmq") >= 0);
  CHECK(mo_policy_backend_find(&cfg, "carrier-pigeon") == -1);
  CHECK(mo_policy_backend_find(&cfg, "") == -1);
  CHECK(mo_policy_backend_find(&cfg, NULL) == -1);
  CHECK(mo_policy_backend_find(NULL, "cyclone") == -1);
}

TEST_CASE("size decides small vs large, threshold inclusive", "[policy]") {
  mo_policy_config_t cfg = default_config();

  SECTION("a small message goes to prefer_small") {
    mo_policy_decision_t d = decide(cfg, request(512));
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
    CHECK(d.fell_back == 0);
  }
  SECTION("the threshold itself still counts as small") {
    /* Off-by-one here would send 8 KiB messages to the heavy backend and
     * quietly reset every latency baseline measured against it. */
    mo_policy_decision_t d = decide(cfg, request(8192));
    CHECK(std::string(d.backend) == "cyclone");
  }
  SECTION("one byte over the threshold goes to prefer_large") {
    mo_policy_decision_t d = decide(cfg, request(8193));
    CHECK(std::string(d.backend) == "fastdds");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
  }
  SECTION("a zero-length message is still a message") {
    mo_policy_decision_t d = decide(cfg, request(0));
    CHECK(std::string(d.backend) == "cyclone");
  }
}

TEST_CASE("an explicit override outranks every other signal", "[policy]") {
  mo_policy_config_t cfg = default_config();
  add_rule(&cfg, 1, 2, 5, "cyclone", "rule-would-say-cyclone");

  mo_policy_request_t req = request(64 * 1024); /* size says fastdds */
  req.area = 1;
  req.service = 2;
  req.operation = 5; /* rule says cyclone */
  req.override_backend = "zmq";

  mo_policy_decision_t d = decide(cfg, req);
  CHECK(std::string(d.backend) == "zmq");
  CHECK(std::string(d.decision) == MO_POLICY_DECISION_OVERRIDE);
}

TEST_CASE("an unusable override is ignored, not obeyed", "[policy]") {
  mo_policy_config_t cfg = default_config();

  SECTION("an unknown backend name falls back to normal policy") {
    mo_policy_request_t req = request(100);
    req.override_backend = "carrier-pigeon";
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
  }
  SECTION("a configured-off backend falls back to normal policy") {
    only_backends(&cfg, 1, 1, 0); /* zmq disabled */
    mo_policy_request_t req = request(100);
    req.override_backend = "zmq";
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
  }
  SECTION("\"auto\" means no preference, for HTTP/JSON callers") {
    mo_policy_request_t req = request(100);
    req.override_backend = "auto";
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
  }
}

TEST_CASE("type rules match the CCSDS triple and support wildcards",
          "[policy]") {
  mo_policy_config_t cfg = default_config();
  add_rule(&cfg, 1, 2, 5, "fastdds", "pdu-bind-large-blob");
  add_rule(&cfg, MO_POLICY_ANY, MO_POLICY_ANY, 9, "zmq", "op9-always-zmq");

  SECTION("an exact triple routes to the rule's backend") {
    mo_policy_request_t req = request(64); /* size would say cyclone */
    req.area = 1;
    req.service = 2;
    req.operation = 5;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "fastdds");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_TYPE_RULE);
    /* The operator note travels with the decision: a routing change has to be
     * traceable to the rule that caused it. */
    CHECK(std::string(d.reason) == "pdu-bind-large-blob");
  }
  SECTION("wildcards match any area/service for that operation") {
    mo_policy_request_t req = request(64);
    req.area = 7;
    req.service = 77;
    req.operation = 9;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "zmq");
    CHECK(std::string(d.reason) == "op9-always-zmq");
  }
  SECTION("a non-matching triple falls through to the size policy") {
    mo_policy_request_t req = request(64);
    req.area = 3;
    req.service = 3;
    req.operation = 3;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
  }
  SECTION("the first matching rule wins") {
    add_rule(&cfg, 1, 2, 5, "zmq", "second-match");
    mo_policy_request_t req = request(64);
    req.area = 1;
    req.service = 2;
    req.operation = 5;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "fastdds");
    CHECK(std::string(d.reason) == "pdu-bind-large-blob");
  }
  SECTION("a rule for a disabled backend is skipped, not obeyed") {
    cfg.backends[mo_policy_backend_find(&cfg, "fastdds")].enabled = 0;
    mo_policy_request_t req = request(64);
    req.area = 1;
    req.service = 2;
    req.operation = 5;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
  }
}

TEST_CASE("QoS level 3 only rides a backend that can acknowledge", "[policy]") {
  mo_policy_config_t cfg = default_config();

  SECTION("a small acknowledged message leaves the small backend") {
    /* cyclone is configured without qos3 in the default table: an ack'ed
     * interaction must not be handed to a best-effort transport. */
    mo_policy_request_t req = request(256);
    req.qos_level = 3;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "fastdds");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_QOS);
  }
  SECTION("when nothing can ack, the message is refused, not downgraded") {
    only_backends(&cfg, 1, 0, 0); /* cyclone only, no qos3 capability */
    mo_policy_request_t req = request(256);
    req.qos_level = 3;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_UNAVAILABLE);
    CHECK(std::string(d.reason).find("QoS") != std::string::npos);
  }
  SECTION("lower QoS levels keep the size preference") {
    mo_policy_request_t req = request(256);
    req.qos_level = 2;
    mo_policy_decision_t d = decide(cfg, req);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_SIZE_THRESHOLD);
  }
}

TEST_CASE("health moves traffic off a failing backend", "[policy]") {
  mo_policy_config_t cfg = default_config();
  const mo_policy_health_t health[] = {{"cyclone", 0, 0.5}};

  SECTION("an unhealthy favourite is replaced and the fallback is recorded") {
    mo_policy_decision_t d = decide(cfg, request(100), health, 1);
    CHECK(std::string(d.backend) == "fastdds");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_FALLBACK);
    CHECK(d.fell_back == 1);
  }
  SECTION("the error-rate threshold counts as unhealthy") {
    const mo_policy_health_t at_threshold[] = {{"cyclone", 1, 0.1}};
    mo_policy_decision_t d = decide(cfg, request(100), at_threshold, 1);
    CHECK(std::string(d.backend) == "fastdds");
    CHECK(d.fell_back == 1);
  }
  SECTION("just under the threshold stays healthy") {
    const mo_policy_health_t below[] = {{"cyclone", 1, 0.09}};
    mo_policy_decision_t d = decide(cfg, request(100), below, 1);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(d.fell_back == 0);
  }
  SECTION("fallback disabled keeps the preferred backend despite health") {
    cfg.fallback_enabled = 0;
    mo_policy_decision_t d = decide(cfg, request(100), health, 1);
    CHECK(std::string(d.backend) == "cyclone");
    CHECK(d.fell_back == 0);
  }
  SECTION("the last healthy backend is better than refusing") {
    const mo_policy_health_t all[] = {
        {"cyclone", 0, 0.5}, {"fastdds", 0, 0.5}, {"zmq", 1, 0.0}};
    mo_policy_decision_t d = decide(cfg, request(100), all, 3);
    CHECK(std::string(d.backend) == "zmq");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_FALLBACK);
  }
}

TEST_CASE("nothing available is reported, never guessed", "[policy]") {
  mo_policy_config_t cfg = default_config();

  SECTION("a disabled table cannot route") {
    only_backends(&cfg, 0, 0, 0);
    mo_policy_decision_t d = decide(cfg, request(100));
    CHECK(std::string(d.backend) == "");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_UNAVAILABLE);
  }
  SECTION("an empty table cannot route") {
    cfg.n_backends = 0;
    mo_policy_decision_t d = decide(cfg, request(100));
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_UNAVAILABLE);
  }
  SECTION("no config at all cannot route") {
    mo_policy_request_t req = request(100);
    mo_policy_decision_t out;
    std::memset(&out, 0, sizeof(out));
    CHECK(mo_policy_decide(NULL, &req, NULL, 0, &out) == -1);
    CHECK(std::string(out.decision) == MO_POLICY_DECISION_UNAVAILABLE);
  }
  SECTION("the return value distinguishes routed from refused") {
    mo_policy_request_t req = request(100);
    mo_policy_decision_t out;
    std::memset(&out, 0, sizeof(out));
    CHECK(mo_policy_decide(&cfg, &req, NULL, 0, &out) == 0);
    only_backends(&cfg, 0, 0, 0);
    CHECK(mo_policy_decide(&cfg, &req, NULL, 0, &out) == -1);
  }
}
