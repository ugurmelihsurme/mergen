/*
 * test_router — B-042 (REQ-REP-01): the pure core of the runtime reporting
 * layer (slots, real counters, window maths, percentiles, config window).
 *
 * Pure logic only, per tests/CMakeLists.txt: no sockets, no transport, no
 * sleeps, no logging (mo_log stays uninitialised in unit tests, so any
 * accidental emit path is a silent no-op — the emission itself is proven
 * live by scripts/check_routing.sh). The runtime glue (mo_router_emit.c)
 * is deliberately NOT linked here.
 *
 * MIT — mo_dds_app
 */
#include "momaldds/mo_router.h"

#include <catch2/catch.hpp>

#include <cstdio>
#include <cstring>

#include "momaldds/mo_dds_core.h" /* MO_DDS_CHUNK_THRESHOLD */
#include "mal_message.h"

namespace {

/* A registered-but-handle-less backend for slot tests (the pure core never
 * dereferences the handle — mirroring that the counters live in the slot). */
mo_router_slot_t *slot_of(mo_router_t *r, const char *name) {
  int i = mo_router_find_slot(r, name);
  REQUIRE(i >= 0);
  return &r->slots[i];
}

} // namespace

TEST_CASE("router: init applies defaults and clamps the window", "[router]") {
  mo_router_t r;
  std::memset(&r, 0, sizeof r);
  mo_router_init(&r, nullptr, 0);
  REQUIRE(r.inited == 1);
  REQUIRE(r.n_slots == 0);
  REQUIRE(r.window_sec == MO_ROUTER_WINDOW_DEFAULT_SEC);
  /* NULL cfg -> policy defaults (the loader's documented defaults). */
  REQUIRE(std::strcmp(r.cfg.prefer_small, "cyclone") == 0);
  REQUIRE(r.cfg.size_threshold_bytes == (size_t)MO_DDS_CHUNK_THRESHOLD);
  mo_router_shutdown(&r);
  mo_router_shutdown(&r); /* idempotent */

  mo_policy_config_t cfg;
  mo_policy_config_default(&cfg);
  cfg.prefer_large[0] = 'z';
  mo_router_init(&r, &cfg, 7);
  REQUIRE(r.window_sec == 7);
  REQUIRE(r.cfg.prefer_large[0] == 'z');
  mo_router_shutdown(&r);
}

TEST_CASE("router: slots register by name, first wins, lookup is NULL-safe",
          "[router]") {
  mo_router_t r;
  std::memset(&r, 0, sizeof r);
  mo_router_init(&r, nullptr, 5);

  mo_router_add_backend(&r, "zmq", nullptr);
  mo_router_add_backend(&r, "cyclone", nullptr);
  mo_router_add_backend(&r, "zmq", nullptr); /* duplicate: ignored */
  REQUIRE(r.n_slots == 2);
  REQUIRE(mo_router_find_slot(&r, "zmq") == 0);
  REQUIRE(mo_router_find_slot(&r, "cyclone") == 1);
  REQUIRE(mo_router_find_slot(&r, "fastdds") == -1);
  REQUIRE(mo_router_find_slot(&r, nullptr) == -1);
  REQUIRE(mo_router_find_slot(nullptr, "zmq") == -1);

  /* Beyond capacity: ignored, no corruption. */
  for (size_t i = 0; i < MO_POLICY_BACKENDS_MAX + 4; ++i) {
    char name[MO_POLICY_NAME_MAX];
    std::snprintf(name, sizeof name, "b%zu", i);
    mo_router_add_backend(&r, name, nullptr);
  }
  REQUIRE(r.n_slots == MO_POLICY_BACKENDS_MAX);

  /* NULL router is a no-op, not a crash. */
  mo_router_add_backend(nullptr, "zmq", nullptr);
  mo_router_shutdown(&r);
}

TEST_CASE("router: request from MAL message maps every policy input",
          "[router]") {
  mal_message_t *msg = mal_message_new_void();
  REQUIRE(msg != nullptr);
  mal_message_set_service_area(msg, 3);
  mal_message_set_service(msg, 17);
  mal_message_set_operation(msg, 5);
  mal_message_set_qoslevel(msg, MAL_QOSLEVEL_ASSURED);
  mal_message_set_interaction_type(msg, MAL_INTERACTIONTYPE_PUBSUB);
  mal_message_set_body_length(msg, 49152u);
  mal_message_set_transaction_id(msg, 8291);

  mo_policy_request_t req;
  std::memset(&req, 0, sizeof req);
  mo_router_request_from_message(msg, &req);
  REQUIRE(req.area == 3);
  REQUIRE(req.service == 17);
  REQUIRE(req.operation == 5);
  REQUIRE(req.qos_level == (int)MAL_QOSLEVEL_ASSURED);
  REQUIRE(req.size_bytes == 49152u); /* body length: documented proxy */
  REQUIRE(req.override_backend == nullptr); /* binding path: no hatch */

  /* A NULL message yields an all-unknown request (MO_POLICY_ANY). */
  mo_policy_request_t unk;
  std::memset(&unk, 0, sizeof unk);
  mo_router_request_from_message(nullptr, &unk);
  REQUIRE(unk.area == MO_POLICY_ANY);
  REQUIRE(unk.service == MO_POLICY_ANY);
  REQUIRE(unk.operation == MO_POLICY_ANY);
  REQUIRE(unk.qos_level == MO_POLICY_ANY);
  REQUIRE(unk.size_bytes == 0);
  REQUIRE(unk.override_backend == nullptr);

  mal_message_destroy(&msg, nullptr);
}

TEST_CASE("router: health reflects the windowed error rate", "[router]") {
  mo_router_t r;
  std::memset(&r, 0, sizeof r);
  mo_router_init(&r, nullptr, 5);
  mo_router_add_backend(&r, "zmq", nullptr);
  mo_router_add_backend(&r, "cyclone", nullptr);
  r.cfg.fallback_enabled = 1;
  r.cfg.error_rate_threshold = 0.1; /* pin: not the default's business */

  /* zmq: 10 sends, 1 failed -> error rate 1/11 ≈ 0.0909.
   * Threshold 0.1 -> healthy. Tighten to 0.05 -> unhealthy. */
  for (int i = 0; i < 10; ++i) {
    REQUIRE(mo_router_count_tx(&r, "zmq", 0, 100 + i) == 0);
  }
  REQUIRE(mo_router_count_tx(&r, "zmq", -1, 7) == 0);

  mo_policy_health_t health[MO_POLICY_BACKENDS_MAX];
  size_t n = mo_router_health(&r, health, MO_POLICY_BACKENDS_MAX);
  REQUIRE(n == 2);
  bool saw_zmq = false, saw_cy = false;
  for (size_t i = 0; i < n; ++i) {
    if (std::strcmp(health[i].name, "zmq") == 0) {
      saw_zmq = true;
      REQUIRE(health[i].healthy == 1); /* 0.0909 < 0.1 */
      REQUIRE(health[i].error_rate > 0.09);
      REQUIRE(health[i].error_rate < 0.091);
    } else if (std::strcmp(health[i].name, "cyclone") == 0) {
      saw_cy = true;
      REQUIRE(health[i].healthy == 1); /* no traffic -> rate 0 */
      REQUIRE(health[i].error_rate == 0.0);
    }
  }
  REQUIRE(saw_zmq);
  REQUIRE(saw_cy);

  r.cfg.error_rate_threshold = 0.05;
  n = mo_router_health(&r, health, MO_POLICY_BACKENDS_MAX);
  for (size_t i = 0; i < n; ++i) {
    if (std::strcmp(health[i].name, "zmq") == 0) {
      REQUIRE(health[i].healthy == 0); /* 0.0909 >= 0.05 */
    }
  }

  /* Fallback disabled -> everything healthy regardless of rate. */
  r.cfg.fallback_enabled = 0;
  n = mo_router_health(&r, health, MO_POLICY_BACKENDS_MAX);
  for (size_t i = 0; i < n; ++i) {
    REQUIRE(health[i].healthy == 1);
  }

  mo_router_shutdown(&r);
}

TEST_CASE("router: window expiry is time-based", "[router]") {
  mo_router_t r;
  std::memset(&r, 0, sizeof r);
  mo_router_init(&r, nullptr, 5);
  r.window_start_us = 1000000ull; /* pin: window [1s, 6s) */

  REQUIRE(mo_router_window_expired(&r, 1000000ull) == 0);
  REQUIRE(mo_router_window_expired(&r, 5999999ull) == 0);
  REQUIRE(mo_router_window_expired(&r, 6000000ull) == 1);
  REQUIRE(mo_router_window_expired(&r, 90000000ull) == 1);

  mo_router_reset_window(&r, 90000000ull);
  REQUIRE(r.window_start_us == 90000000ull);
  REQUIRE(mo_router_window_expired(&r, 90000000ull) == 0);
  REQUIRE(mo_router_window_expired(&r, 95000000ull) == 1);

  mo_router_shutdown(&r);
}

TEST_CASE("router: percentiles over the latency ring", "[router]") {
  mo_router_slot_t s;
  std::memset(&s, 0, sizeof s);
  unsigned long long p50 = 12345, p99 = 54321;

  /* Empty ring -> 0/0. */
  mo_router_percentiles(&s, &p50, &p99);
  REQUIRE(p50 == 0);
  REQUIRE(p99 == 0);

  /* n=100, values 1..100: p50 = sorted[n/2] = sorted[50] = 51;
   * p99 = sorted[min(99, 99*100/100)] = sorted[99] = 100. */
  for (unsigned long long v = 1; v <= 100; ++v) {
    s.lat[s.lat_head] = v;
    s.lat_head = (s.lat_head + 1) % MO_ROUTER_LAT_RING;
    if (s.lat_n < MO_ROUTER_LAT_RING) s.lat_n++;
  }
  mo_router_percentiles(&s, &p50, &p99);
  REQUIRE(p50 == 51);
  REQUIRE(p99 == 100);
  REQUIRE(s.lat_n == 100); /* ring untouched by the sort */

  /* Ring wraps at capacity: 600 pushes into 512 slots overwrite the oldest
   * (values 1..88), keeping 89..600; p50 = sorted[256] = 345,
   * p99 = sorted[min(511, 99*512/100=506)] = sorted[506] = 595. */
  std::memset(&s, 0, sizeof s);
  for (unsigned long long v = 1; v <= 600; ++v) {
    s.lat[s.lat_head] = v;
    s.lat_head = (s.lat_head + 1) % MO_ROUTER_LAT_RING;
    if (s.lat_n < MO_ROUTER_LAT_RING) s.lat_n++;
  }
  REQUIRE(s.lat_n == MO_ROUTER_LAT_RING);
  mo_router_percentiles(&s, &p50, &p99);
  REQUIRE(p50 == 345); /* sorted[256]; kept values 89..600 -> 89+256=345 */
  REQUIRE(p99 == 595); /* sorted[506] -> 89+506=595 */
}

TEST_CASE("router: counters accumulate per slot; reset clears window only",
          "[router]") {
  mo_router_t r;
  std::memset(&r, 0, sizeof r);
  mo_router_init(&r, nullptr, 5);
  mo_router_add_backend(&r, "zmq", nullptr);

  for (int i = 0; i < 3; ++i) {
    REQUIRE(mo_router_count_tx(&r, "zmq", 0, 10 + i) == 0);
  }
  REQUIRE(mo_router_count_tx(&r, "zmq", -1, 5) == 0); /* failed send */
  REQUIRE(mo_router_count_rx(&r, "zmq") == 0);
  REQUIRE(mo_router_count_rx(&r, "zmq") == 0);

  mo_router_slot_t *z = slot_of(&r, "zmq");
  REQUIRE(z->tx_messages == 4);
  REQUIRE(z->rx_messages == 2);
  REQUIRE(z->errors == 1);
  REQUIRE(z->win_tx == 4);
  REQUIRE(z->win_rx == 2);
  REQUIRE(z->win_errors == 1);
  REQUIRE(z->lat_n == 4); /* every send attempt samples latency */

  /* Unknown name: rejected, no state change anywhere. */
  REQUIRE(mo_router_count_tx(&r, "fastdds", 0, 1) == -1);
  REQUIRE(mo_router_count_rx(&r, "fastdds") == -1);
  REQUIRE(r.slots[0].tx_messages == 4);

  mo_router_reset_window(&r, 777000ull);
  REQUIRE(z->win_tx == 0);
  REQUIRE(z->win_rx == 0);
  REQUIRE(z->win_errors == 0);
  REQUIRE(z->lat_n == 0);
  REQUIRE(z->tx_messages == 4); /* cumulative survives the window */
  REQUIRE(z->rx_messages == 2);
  REQUIRE(z->errors == 1);

  REQUIRE(mo_router_count_tx(&r, "zmq", 0, 42) == 0);
  REQUIRE(z->win_tx == 1);
  REQUIRE(z->tx_messages == 5);
  REQUIRE(z->lat_n == 1);

  mo_router_shutdown(&r);
}

TEST_CASE("router: interaction names are stable for every enum value",
          "[router]") {
  REQUIRE(std::strcmp(mo_router_interaction_name(MAL_INTERACTIONTYPE_SEND),
                      "SEND") == 0);
  REQUIRE(std::strcmp(mo_router_interaction_name(MAL_INTERACTIONTYPE_SUBMIT),
                      "SUBMIT") == 0);
  REQUIRE(std::strcmp(mo_router_interaction_name(MAL_INTERACTIONTYPE_REQUEST),
                      "REQUEST") == 0);
  REQUIRE(std::strcmp(mo_router_interaction_name(MAL_INTERACTIONTYPE_INVOKE),
                      "INVOKE") == 0);
  REQUIRE(std::strcmp(
      mo_router_interaction_name(MAL_INTERACTIONTYPE_PROGRESS), "PROGRESS") ==
      0);
  REQUIRE(std::strcmp(
      mo_router_interaction_name(MAL_INTERACTIONTYPE_PUBSUB), "PUBSUB") == 0);
  REQUIRE(std::strcmp(mo_router_interaction_name(99), "UNKNOWN") == 0);
  REQUIRE(std::strcmp(mo_router_interaction_name(-1), "UNKNOWN") == 0);
}

TEST_CASE("router: config window parse — value, missing, malformed",
          "[router]") {
  unsigned long long win = 0;

  mo_router_parse_window(
      R"({"reporting":{"stats_window_sec":3}})", &win);
  REQUIRE(win == 3);

  /* Missing section / key -> default. */
  mo_router_parse_window(R"({"backends":{}})", &win);
  REQUIRE(win == MO_ROUTER_WINDOW_DEFAULT_SEC);
  mo_router_parse_window(R"({"reporting":{"stats_window_sec":"5"}})", &win);
  REQUIRE(win == MO_ROUTER_WINDOW_DEFAULT_SEC); /* wrong type -> default */
  mo_router_parse_window(R"({"reporting":{"stats_window_sec":0}})", &win);
  REQUIRE(win == MO_ROUTER_WINDOW_DEFAULT_SEC); /* non-positive -> default */
  mo_router_parse_window(R"({"reporting":{"stats_window_sec":-2}})", &win);
  REQUIRE(win == MO_ROUTER_WINDOW_DEFAULT_SEC);
  mo_router_parse_window("", &win);
  REQUIRE(win == MO_ROUTER_WINDOW_DEFAULT_SEC);
  mo_router_parse_window("{not json", &win);
  REQUIRE(win == MO_ROUTER_WINDOW_DEFAULT_SEC);
  mo_router_parse_window(nullptr, &win);
  REQUIRE(win == MO_ROUTER_WINDOW_DEFAULT_SEC);

  /* A valid policy section must not disturb the window parse. */
  mo_router_parse_window(
      R"({"default_policy":{"prefer_large":"zmq"},
          "reporting":{"stats_window_sec":9}})",
      &win);
  REQUIRE(win == 9);
}