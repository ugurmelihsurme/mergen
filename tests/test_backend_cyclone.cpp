/*
 * B-021 smoke test: the Cyclone DDS backend round-trips a MAL message.
 *
 * Built only when MO_TRANSPORT_DDS_CYCLONE=ON (tests/CMakeLists.txt). This is
 * the integration smoke the unit-test policy leaves to a gated file: it runs
 * a real DDS participant in-process — a writer and a reader on the same topic
 * — and asserts the bytes come back bit-identical.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "mal.h"
#include "mal_ctx.h"
#include "mal_endpoint.h"
#include "mal_message.h"
#include "mal_poller.h"
#include "momaldds/backend_ops.h"
#include "momaldds/mo_dds_core.h"
}

#include <cstdlib>
#include <cstring>
#include <string>

namespace {

const char *kUriId = "localhost/1/2/3/chan0";  // topic MO_1_2_3_chan0
const char kBody[] = "0123456789abcdef";

mal_message_t *make_message() {
  mal_message_t *msg = mal_message_new_void();
  REQUIRE(msg != nullptr);
  char *uri_to = strdup("dds://localhost/1/2/3/chan0");
  REQUIRE(uri_to != nullptr);
  mal_message_set_uri_to(msg, uri_to);
  mal_message_set_free_uri_to(msg, true);
  char *uri_from = strdup("dds://localhost/1/2/3/4/chan0");
  REQUIRE(uri_from != nullptr);
  mal_message_set_uri_from(msg, uri_from);
  mal_message_set_free_uri_from(msg, true);
  char *body = static_cast<char *>(malloc(16));
  REQUIRE(body != nullptr);
  memcpy(body, kBody, 16);
  mal_message_set_body(msg, body);
  mal_message_set_body_length(msg, 16);
  mal_message_set_transaction_id(msg, 42);
  mal_message_set_service_area(msg, 1);
  mal_message_set_service(msg, 2);
  mal_message_set_operation(msg, 3);
  return msg;
}

TEST_CASE("cyclone backend round-trips a 16-byte payload", "[cyclone]") {
  mo_backend_registry_init();
  REQUIRE(mo_backend_available("cyclone"));

  mo_backend_t *backend = mo_backend_create("cyclone", "localhost", "0");
  REQUIRE(backend != nullptr);
  REQUIRE(mo_backend_start(backend) == 0);
  mal_ctx_t *ctx = mo_backend_get_mal_ctx(backend);
  REQUIRE(ctx != nullptr);

  mal_uri_t *uri = mal_ctx_create_uri(ctx, const_cast<char *>(kUriId));
  REQUIRE(uri != nullptr);
  mal_endpoint_t *ep = mal_endpoint_new(ctx, uri);
  REQUIRE(ep != nullptr);
  void *epd = mal_ctx_create_endpoint(ctx, ep);
  REQUIRE(epd != nullptr);
  mal_poller_t *poller = mal_poller_new(ctx);
  REQUIRE(poller != nullptr);
  void *pd = mal_ctx_create_poller(ctx, poller);
  REQUIRE(pd != nullptr);
  REQUIRE(mal_ctx_poller_add_endpoint(ctx, poller, ep) == 0);

  mal_message_t *msg = make_message();
  REQUIRE(mal_ctx_send_message(ctx, ep, msg) == 0);

  mal_endpoint_t *ready = nullptr;
  REQUIRE(mal_ctx_poller_wait(ctx, poller, &ready, 5000) == 0);
  REQUIRE(ready == ep);
  mal_message_t *rx = nullptr;
  REQUIRE(mal_ctx_recv_message(ctx, ready, &rx) == 0);
  REQUIRE(rx != nullptr);
  REQUIRE(mal_message_get_body_length(rx) == 16);
  REQUIRE(mal_message_get_body(rx) != nullptr);
  REQUIRE(std::memcmp(mal_message_get_body(rx), kBody, 16) == 0);
  REQUIRE(mal_message_get_transaction_id(rx) == 42);
  REQUIRE(mal_message_get_service(rx) == 2);
  REQUIRE(mal_message_get_operation(rx) == 3);

  mal_message_destroy(&rx, nullptr);
  mal_message_destroy(&msg, nullptr);
  REQUIRE(mal_ctx_poller_del_endpoint(ctx, poller, ep) == 0);
  void *pdp = pd;
  mal_ctx_destroy_poller(ctx, &pdp);
  mal_endpoint_destroy(&ep);
  mo_backend_stop(backend);
  mo_backend_destroy(backend);
}

TEST_CASE("cyclone topic naming", "[cyclone]") {
  const char *cases[][2] = {
      {"dds://host:7/1/2/3/chan0", "MO_1_2_3_chan0"},
      {"dds://host/chan0", "MO_chan0"},
  };
  for (const auto &c : cases) {
    REQUIRE(std::string(mo_dds_topic_from_uri(c[0])) == c[1]);
  }
  REQUIRE(mo_dds_topic_from_uri("dds://host") == nullptr);
  REQUIRE(mo_dds_topic_from_uri(nullptr) == nullptr);
}

/* B-022 sub-step 3: an oversized payload crosses the real DDS transport.
 * The codec wraps it in a MODC chunk frame (encode) and reassembles it
 * (decode); the backend never sees the difference — this test pins that the
 * bytes come back bit-identical end to end. */
TEST_CASE("cyclone backend round-trips a chunked large payload", "[cyclone]") {
  const unsigned int body_len = MO_DDS_CHUNK_THRESHOLD + 1000;
  std::string body(body_len, '\0');
  for (unsigned int i = 0; i < body_len; ++i) {
    body[i] = static_cast<char>((i * 31u + 7u) & 0xffu);
  }

  mo_backend_registry_init();
  REQUIRE(mo_backend_available("cyclone"));

  mo_backend_t *backend = mo_backend_create("cyclone", "localhost", "0");
  REQUIRE(backend != nullptr);
  REQUIRE(mo_backend_start(backend) == 0);
  mal_ctx_t *ctx = mo_backend_get_mal_ctx(backend);
  REQUIRE(ctx != nullptr);

  mal_uri_t *uri = mal_ctx_create_uri(ctx, const_cast<char *>(kUriId));
  REQUIRE(uri != nullptr);
  mal_endpoint_t *ep = mal_endpoint_new(ctx, uri);
  REQUIRE(ep != nullptr);
  void *epd = mal_ctx_create_endpoint(ctx, ep);
  REQUIRE(epd != nullptr);
  mal_poller_t *poller = mal_poller_new(ctx);
  REQUIRE(poller != nullptr);
  void *pd = mal_ctx_create_poller(ctx, poller);
  REQUIRE(pd != nullptr);
  REQUIRE(mal_ctx_poller_add_endpoint(ctx, poller, ep) == 0);

  mal_message_t *msg = mal_message_new_void();
  REQUIRE(msg != nullptr);
  char *uri_to = strdup("dds://localhost/1/2/3/chan0");
  REQUIRE(uri_to != nullptr);
  mal_message_set_uri_to(msg, uri_to);
  mal_message_set_free_uri_to(msg, true);
  char *uri_from = strdup("dds://localhost/1/2/3/4/chan0");
  REQUIRE(uri_from != nullptr);
  mal_message_set_uri_from(msg, uri_from);
  mal_message_set_free_uri_from(msg, true);
  char *raw = static_cast<char *>(malloc(body_len));
  REQUIRE(raw != nullptr);
  memcpy(raw, body.data(), body_len);
  mal_message_set_body(msg, raw);
  mal_message_set_body_length(msg, body_len);
  mal_message_set_transaction_id(msg, 4242);
  REQUIRE(mal_ctx_send_message(ctx, ep, msg) == 0);

  mal_endpoint_t *ready = nullptr;
  REQUIRE(mal_ctx_poller_wait(ctx, poller, &ready, 10000) == 0);
  REQUIRE(ready == ep);
  mal_message_t *rx = nullptr;
  REQUIRE(mal_ctx_recv_message(ctx, ready, &rx) == 0);
  REQUIRE(rx != nullptr);
  REQUIRE(mal_message_get_body_length(rx) == body_len);
  REQUIRE(mal_message_get_body(rx) != nullptr);
  REQUIRE(std::memcmp(mal_message_get_body(rx), body.data(), body_len) == 0);
  REQUIRE(mal_message_get_transaction_id(rx) == 4242);

  mal_message_destroy(&rx, nullptr);
  mal_message_destroy(&msg, nullptr);
  REQUIRE(mal_ctx_poller_del_endpoint(ctx, poller, ep) == 0);
  void *pdp = pd;
  mal_ctx_destroy_poller(ctx, &pdp);
  mal_endpoint_destroy(&ep);
  mo_backend_stop(backend);
  mo_backend_destroy(backend);
}

}  // namespace
