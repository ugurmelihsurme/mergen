/*
 * Unit tests for the router config loader (B-041) — the adapter that turns
 * config/mo_dds_router.json into a mo_policy_config_t.
 *
 * The seam is deliberately the *text*, not the file: parsing is pure and must
 * not need a filesystem. What is tested hard is the failure path, because a
 * router that silently loads half a policy routes traffic that nobody asked
 * for — every rejection has to say which key was wrong.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "momaldds/mo_policy.h"
}

#include <cstring>
#include <string>

namespace {

mo_policy_config_t load(const char *text, char *err = NULL, size_t errlen = 0) {
  mo_policy_config_t cfg;
  int rc = mo_policy_config_load_json(text, &cfg, err, errlen);
  /* On failure the config must still be the documented default, never a
   * half-parsed mix of defaults and fragments. */
  if (rc != 0)
    mo_policy_config_default(&cfg);
  return cfg;
}

std::string load_err(const char *text) {
  char err[256];
  err[0] = '\0';
  mo_policy_config_t cfg;
  mo_policy_config_load_json(text, &cfg, err, sizeof(err));
  return std::string(err);
}

} // namespace

TEST_CASE("the documented router file loads as documented", "[policy][config]") {
  const char *json = R"JSON({
    "backends": {
      "cyclone": { "enabled": true,  "domain": 0, "supports_qos3": false },
      "fastdds": { "enabled": true,  "domain": 0, "supports_qos3": true  },
      "zmq":     { "enabled": false }
    },
    "default_policy": {
      "size_threshold_bytes": 4096,
      "prefer_small": "cyclone",
      "prefer_large": "fastdds"
    },
    "type_rules": [
      { "match": { "area": 1, "service": 2, "operation": 5 },
        "backend": "fastdds", "reason": "pdu-bind-large-blob" }
    ],
    "fallback": { "enabled": true, "error_rate_threshold": 0.25, "window_sec": 10 },
    "reporting": { "log_file": "mo_routing.jsonl", "stats_window_sec": 5 }
  })JSON";

  char err[256] = "";
  mo_policy_config_t cfg;
  REQUIRE(mo_policy_config_load_json(json, &cfg, err, sizeof(err)) == 0);
  CHECK(std::string(err) == "");

  CHECK(cfg.n_backends == 3u);
  CHECK(cfg.size_threshold_bytes == 4096u);
  CHECK(cfg.n_rules == 1u);
  CHECK(cfg.rules[0].area == 1);
  CHECK(cfg.rules[0].service == 2);
  CHECK(cfg.rules[0].operation == 5);
  CHECK(std::string(cfg.rules[0].backend) == "fastdds");
  CHECK(std::string(cfg.rules[0].reason) == "pdu-bind-large-blob");
  CHECK(cfg.fallback_enabled == 1);
  CHECK(cfg.error_rate_threshold == Approx(0.25));

  SECTION("and the loaded policy decides what the file says") {
    mo_policy_request_t req;
    mo_policy_decision_t d;
    std::memset(&req, 0, sizeof(req));
    req.area = 1;
    req.service = 2;
    req.operation = 5;
    req.size_bytes = 100; /* size would say cyclone; the rule must win */
    req.qos_level = MO_POLICY_ANY;
    REQUIRE(mo_policy_decide(&cfg, &req, NULL, 0, &d) == 0);
    CHECK(std::string(d.backend) == "fastdds");

    /* The config disabled zmq, so the escape hatch cannot point at it. */
    req.override_backend = "zmq";
    REQUIRE(mo_policy_decide(&cfg, &req, NULL, 0, &d) == 0);
    CHECK(std::string(d.backend) == "fastdds");
    CHECK(std::string(d.decision) == MO_POLICY_DECISION_TYPE_RULE);
  }
}

TEST_CASE("missing sections keep the documented defaults", "[policy][config]") {
  SECTION("an empty object is a valid, default policy") {
    mo_policy_config_t cfg = load("{}");
    mo_policy_config_t def;
    mo_policy_config_default(&def);
    CHECK(cfg.n_backends == def.n_backends);
    CHECK(cfg.size_threshold_bytes == def.size_threshold_bytes);
    CHECK(cfg.n_rules == 0u);
    CHECK(cfg.fallback_enabled == def.fallback_enabled);
  }
  SECTION("a single override does not reset its neighbours") {
    mo_policy_config_t cfg =
        load(R"({"default_policy":{"size_threshold_bytes":1024}})");
    CHECK(cfg.size_threshold_bytes == 1024u);
    CHECK(std::string(cfg.prefer_small) == "cyclone");
    CHECK(std::string(cfg.prefer_large) == "fastdds");
  }
  SECTION("a backend with no options is enabled with no capabilities") {
    mo_policy_config_t cfg = load(R"({"backends":{"cyclone":{}}})");
    REQUIRE(cfg.n_backends == 1u);
    CHECK(cfg.backends[0].enabled == 1);
    CHECK(cfg.backends[0].supports_qos3 == 0);
  }
  SECTION("unknown keys are ignored so a newer file still loads") {
    mo_policy_config_t cfg =
        load(R"({"default_policy":{"size_threshold_bytes":2048,"future":"x"},"future":[1]})");
    CHECK(cfg.size_threshold_bytes == 2048u);
  }
}

TEST_CASE("a broken config is refused with the offending key", "[policy][config]") {
  char err[256];

  SECTION("malformed JSON") {
    mo_policy_config_t cfg;
    CHECK(mo_policy_config_load_json("{\"default_policy\":", &cfg, err,
                                     sizeof(err)) == -1);
    CHECK(std::string(err).size() > 0u);
  }
  SECTION("a value of the wrong type names the key") {
    std::string e = load_err(R"({"default_policy":{"size_threshold_bytes":"8k"}})");
    CHECK_THAT(e, Catch::Contains("size_threshold_bytes"));
  }
  SECTION("fallback threshold outside 0..1 is refused") {
    CHECK_THAT(load_err(R"({"fallback":{"error_rate_threshold":5}})"),
               Catch::Contains("error_rate_threshold"));
  }
  SECTION("a rule may not point at a backend the file does not declare") {
    /* A typo here never matches at runtime, which looks like random routing —
     * so it is a load-time error, not a warning. */
    CHECK_THAT(load_err(R"({"backends":{"cyclone":{}},"type_rules":[{"match":{"area":1},"backend":"ciclone"}]})"),
               Catch::Contains("type_rules[0]"));
  }
  SECTION("a rule needs a match object and a backend") {
    CHECK_THAT(load_err(R"({"type_rules":[{"backend":"zmq"}]})"),
               Catch::Contains("type_rules[0]"));
    CHECK_THAT(load_err(R"({"type_rules":[{"match":{"area":1}}]})"),
               Catch::Contains("type_rules[0]"));
  }
  SECTION("backends must be an object of objects") {
    CHECK_THAT(load_err(R"({"backends":{"zmq":true}})"),
               Catch::Contains("backends"));
  }
  SECTION("too many rules is refused, never silently truncated") {
    std::string many = "{\"type_rules\":[";
    for (int i = 0; i < MO_POLICY_RULES_MAX + 1; i++) {
      if (i)
        many += ",";
      many += "{\"match\":{\"area\":" + std::to_string(i) + "},\"backend\":\"zmq\"}";
    }
    many += "]}";
    CHECK_THAT(load_err(many.c_str()), Catch::Contains("type_rules"));
  }
  SECTION("a backend name that does not fit is refused") {
    CHECK_THAT(load_err("{\"backends\":{\"a-very-long-backend-name\":{}}}"),
               Catch::Contains("backends"));
  }
  SECTION("NULL input is refused") {
    mo_policy_config_t cfg;
    CHECK(mo_policy_config_load_json(NULL, &cfg, err, sizeof(err)) == -1);
  }
}

TEST_CASE("load_file reports a missing file instead of loading defaults",
          "[policy][config]") {
  char err[256];
  err[0] = '\0';
  mo_policy_config_t cfg;
  CHECK(mo_policy_config_load_file("/nonexistent/mo_dds_router.json", &cfg, err,
                                   sizeof(err)) == -1);
  CHECK(std::string(err).size() > 0u);
}
