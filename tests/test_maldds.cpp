/*
 * test_maldds.cpp — B-051 contract tests for the frozen facade API
 * (include/momaldds/mo_maldds.h). Pure surface only: config defaults and
 * validation, status names, subscription & handler table semantics
 * (duplicate / capacity / remove), publish -> local-callback dispatch.
 * No sockets, no transports, no sleeps (tests/CMakeLists.txt policy).
 */
#include <catch2/catch.hpp>

#include <cstring>
#include <string>

extern "C" {
#include "momaldds/mo_maldds.h"
}

namespace {

struct capture {
  std::string channel;
  std::string data;
  int calls = 0;
};

void rx_capture(void *user, const char *channel, const uint8_t *data,
                size_t size) {
  capture *c = static_cast<capture *>(user);
  ++c->calls;
  c->channel = channel ? channel : "";
  c->data.assign(reinterpret_cast<const char *>(data), size);
}

mo_maldds_status_t invoke_echo(void *user, const uint8_t *req, size_t req_size,
                               uint8_t *resp, size_t resp_cap,
                               size_t *resp_size) {
  capture *c = static_cast<capture *>(user);
  (void)c;
  const size_t n = req_size < resp_cap ? req_size : resp_cap;
  if (n > 0 && resp != nullptr) {
    std::memcpy(resp, req, n);
  }
  if (resp_size != nullptr) {
    *resp_size = n;
  }
  return MO_MALDDS_OK;
}

mo_maldds_status_t invoke_fail(void *user, const uint8_t *req, size_t req_size,
                               uint8_t *resp, size_t resp_cap,
                               size_t *resp_size) {
  (void)user;
  (void)req;
  (void)req_size;
  (void)resp;
  (void)resp_cap;
  (void)resp_size;
  return MO_MALDDS_ERR_STATE;
}

} // namespace

TEST_CASE("status names are stable, distinct and non-NULL", "[maldds][api]") {
  const mo_maldds_status_t values[] = {
      MO_MALDDS_OK,           MO_MALDDS_ERR_ARG,   MO_MALDDS_ERR_NOMEM,
      MO_MALDDS_ERR_NOTFOUND, MO_MALDDS_ERR_FULL,  MO_MALDDS_ERR_EXISTS,
      MO_MALDDS_ERR_STATE,    MO_MALDDS_ERR_UNSUPPORTED};
  std::string seen[8];
  for (size_t i = 0; i < 8; ++i) {
    const char *name = mo_maldds_status_name(values[i]);
    REQUIRE(name != nullptr);
    REQUIRE(std::strlen(name) > 0);
    seen[i] = name;
  }
  // all distinct
  for (size_t i = 0; i < 8; ++i) {
    for (size_t j = i + 1; j < 8; ++j) {
      REQUIRE(seen[i] != seen[j]);
    }
  }
  // OK must round-trip to the same name
  REQUIRE(mo_maldds_status_name(MO_MALDDS_OK) == seen[0]);
}

TEST_CASE("status name of unknown value", "[maldds][api]") {
  const char *name =
      mo_maldds_status_name(static_cast<mo_maldds_status_t>(12345));
  REQUIRE(name != nullptr);
  REQUIRE(std::strlen(name) > 0);
  // must not collide with any real name
  REQUIRE(std::string(name) != mo_maldds_status_name(MO_MALDDS_ERR_ARG));
}

TEST_CASE("init with defaults and explicit config", "[maldds][api]") {
  mo_maldds_t *h = mo_maldds_init(nullptr);
  REQUIRE(h != nullptr);
  mo_maldds_destroy(h);

  mo_maldds_config_t cfg;
  std::memset(&cfg, 0, sizeof(cfg));
  cfg.backend = "zmq";
  cfg.endpoint = "tcp://127.0.0.1:7777";
  cfg.node_id = "node-a";
  cfg.max_subscriptions = 4;
  cfg.max_handlers = 3;
  h = mo_maldds_init(&cfg);
  REQUIRE(h != nullptr);
  mo_maldds_destroy(h);

  // empty backend string is invalid (NULL means "use default")
  std::memset(&cfg, 0, sizeof(cfg));
  cfg.backend = "";
  REQUIRE(mo_maldds_init(&cfg) == nullptr);

  // destroy(NULL) is a safe no-op (must not crash)
  mo_maldds_destroy(nullptr);
}

TEST_CASE("subscription table: validation, duplicate, capacity, remove",
          "[maldds][api]") {
  mo_maldds_config_t cfg;
  std::memset(&cfg, 0, sizeof(cfg));
  cfg.max_subscriptions = 2;
  mo_maldds_t *h = mo_maldds_init(&cfg);
  REQUIRE(h != nullptr);

  capture a;
  capture b;
  capture c;

  // NULL handle
  REQUIRE(mo_maldds_subscribe(nullptr, "ch", rx_capture, &a) ==
          MO_MALDDS_ERR_ARG);
  // empty / NULL channel
  REQUIRE(mo_maldds_subscribe(h, "", rx_capture, &a) == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_subscribe(h, nullptr, rx_capture, &a) ==
          MO_MALDDS_ERR_ARG);
  // NULL callback
  REQUIRE(mo_maldds_subscribe(h, "ch", nullptr, &a) == MO_MALDDS_ERR_ARG);

  REQUIRE(mo_maldds_subscribe(h, "ch-a", rx_capture, &a) == MO_MALDDS_OK);
  REQUIRE(mo_maldds_subscribe(h, "ch-b", rx_capture, &b) == MO_MALDDS_OK);
  // duplicate channel
  REQUIRE(mo_maldds_subscribe(h, "ch-a", rx_capture, &b) ==
          MO_MALDDS_ERR_EXISTS);
  // capacity
  REQUIRE(mo_maldds_subscribe(h, "ch-c", rx_capture, &c) == MO_MALDDS_ERR_FULL);

  // remove frees a slot; unknown channel -> NOTFOUND; NULL -> ERR_ARG
  REQUIRE(mo_maldds_unsubscribe(h, "ch-a") == MO_MALDDS_OK);
  REQUIRE(mo_maldds_unsubscribe(h, "nope") == MO_MALDDS_ERR_NOTFOUND);
  REQUIRE(mo_maldds_unsubscribe(h, "") == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_unsubscribe(nullptr, "ch") == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_subscribe(h, "ch-a", rx_capture, &c) == MO_MALDDS_OK);

  mo_maldds_destroy(h);
}

TEST_CASE("publish dispatches to the local subscriber", "[maldds][api]") {
  mo_maldds_t *h = mo_maldds_init(nullptr);
  REQUIRE(h != nullptr);

  capture cap;
  REQUIRE(mo_maldds_subscribe(h, "sensor/temp", rx_capture, &cap) ==
          MO_MALDDS_OK);

  const uint8_t payload[] = {'h', 'e', 'l', 'l', 'o'};
  REQUIRE(mo_maldds_publish(h, "sensor/temp", payload, sizeof(payload)) ==
          MO_MALDDS_OK);
  REQUIRE(cap.calls == 1);
  REQUIRE(cap.channel == "sensor/temp");
  REQUIRE(cap.data == std::string("hello", 5));

  // unknown channel: no local subscriber is NOT an error
  REQUIRE(mo_maldds_publish(h, "other", payload, sizeof(payload)) ==
          MO_MALDDS_OK);
  REQUIRE(cap.calls == 1);

  // zero-size publish on a subscribed channel delivers empty data
  REQUIRE(mo_maldds_publish(h, "sensor/temp", nullptr, 0) == MO_MALDDS_OK);
  REQUIRE(cap.calls == 2);
  REQUIRE(cap.data.empty());

  // argument validation
  REQUIRE(mo_maldds_publish(nullptr, "sensor/temp", payload, sizeof(payload)) ==
          MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_publish(h, "", payload, sizeof(payload)) ==
          MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_publish(h, "sensor/temp", nullptr, 5) ==
          MO_MALDDS_ERR_ARG);

  mo_maldds_destroy(h);
}

TEST_CASE("handler table: register, duplicate, capacity, invoke, remove",
          "[maldds][api]") {
  mo_maldds_config_t cfg;
  std::memset(&cfg, 0, sizeof(cfg));
  cfg.max_handlers = 2;
  mo_maldds_t *h = mo_maldds_init(&cfg);
  REQUIRE(h != nullptr);

  capture user_data;

  // validation
  REQUIRE(mo_maldds_register(nullptr, "svc", invoke_echo, &user_data) ==
          MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_register(h, "", invoke_echo, &user_data) ==
          MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_register(h, "svc", nullptr, &user_data) ==
          MO_MALDDS_ERR_ARG);

  REQUIRE(mo_maldds_register(h, "echo", invoke_echo, &user_data) ==
          MO_MALDDS_OK);
  REQUIRE(mo_maldds_register(h, "other", invoke_echo, &user_data) ==
          MO_MALDDS_OK);
  // duplicate service
  REQUIRE(mo_maldds_register(h, "echo", invoke_fail, &user_data) ==
          MO_MALDDS_ERR_EXISTS);
  // capacity
  REQUIRE(mo_maldds_register(h, "third", invoke_echo, &user_data) ==
          MO_MALDDS_ERR_FULL);

  // invoke unknown service
  uint8_t resp[8] = {0};
  size_t resp_size = 0;
  REQUIRE(mo_maldds_invoke(h, "nope", nullptr, 0, resp, sizeof(resp),
                           &resp_size) == MO_MALDDS_ERR_NOTFOUND);

  // invoke echo: payload in, same payload out
  const uint8_t req[] = {'a', 'b', 'c'};
  resp_size = 0;
  std::memset(resp, 0, sizeof(resp));
  REQUIRE(mo_maldds_invoke(h, "echo", req, sizeof(req), resp, sizeof(resp),
                           &resp_size) == MO_MALDDS_OK);
  REQUIRE(resp_size == 3);
  REQUIRE(std::memcmp(resp, req, 3) == 0);

  // invoke argument validation
  REQUIRE(mo_maldds_invoke(nullptr, "echo", req, sizeof(req), resp,
                           sizeof(resp), &resp_size) == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_invoke(h, "", req, sizeof(req), resp, sizeof(resp),
                           &resp_size) == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_invoke(h, "echo", nullptr, 3, resp, sizeof(resp),
                           &resp_size) == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_invoke(h, "echo", req, sizeof(req), nullptr, 4,
                           &resp_size) == MO_MALDDS_ERR_ARG);

  // remove frees a slot and the service disappears
  REQUIRE(mo_maldds_unregister(h, "echo") == MO_MALDDS_OK);
  // handler failure propagates unchanged (the freed slot accepts "fail";
  // max_handlers stays 2 so the capacity check above remains meaningful)
  REQUIRE(mo_maldds_register(h, "fail", invoke_fail, &user_data) ==
          MO_MALDDS_OK);
  REQUIRE(mo_maldds_invoke(h, "fail", req, sizeof(req), resp, sizeof(resp),
                           &resp_size) == MO_MALDDS_ERR_STATE);
  REQUIRE(mo_maldds_unregister(h, "echo") == MO_MALDDS_ERR_NOTFOUND);
  REQUIRE(mo_maldds_unregister(h, "") == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_unregister(nullptr, "echo") == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_invoke(h, "echo", req, sizeof(req), resp, sizeof(resp),
                           &resp_size) == MO_MALDDS_ERR_NOTFOUND);
  // freed slot is reusable: drop "fail" first, then the freed slot accepts a
  // new service (table stays within max_handlers = 2)
  REQUIRE(mo_maldds_unregister(h, "fail") == MO_MALDDS_OK);
  REQUIRE(mo_maldds_register(h, "echo2", invoke_echo, &user_data) ==
          MO_MALDDS_OK);

  mo_maldds_destroy(h);
}

TEST_CASE("poll is a documented no-op without transport", "[maldds][api]") {
  mo_maldds_t *h = mo_maldds_init(nullptr);
  REQUIRE(h != nullptr);

  REQUIRE(mo_maldds_poll(nullptr, 0) == MO_MALDDS_ERR_ARG);
  REQUIRE(mo_maldds_poll(h, 0) == MO_MALDDS_OK);
  REQUIRE(mo_maldds_poll(h, -1) == MO_MALDDS_OK);
  REQUIRE(mo_maldds_poll(h, 1000) == MO_MALDDS_OK);

  mo_maldds_destroy(h);
}