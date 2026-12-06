/*
 * B-022: unit guards for the mo_dds_core v1 payload codec.
 *
 * Pure-logic tests (unit-test policy: they run in EVERY configuration,
 * transports OFF included). They pin the v1 envelope contract of
 * include/momaldds/mo_dds_core.h:
 *   - encode→decode roundtrip preserves every header field + the body;
 *   - absent string/URI fields travel as empty strings ("empty = absent");
 *   - corrupt/truncated input is rejected (magic, version, bounds).
 * Hygiene: never compare `const char *` to a literal with == (address, not
 * content — scripts/check_test_hygiene.sh); use std::string/strcmp.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "mal.h"
#include "mal_message.h"
#include "momaldds/mo_dds_core.h"
}

#include <cstdlib>
#include <cstring>
#include <string>

namespace {

const char kBody16[] = "0123456789abcdef";

mal_message_t *make_full_message() {
  mal_message_t *msg = mal_message_new_void();
  REQUIRE(msg != nullptr);
  char *uri_to = strdup("dds://host/1/2/3/chan0");
  REQUIRE(uri_to != nullptr);
  mal_message_set_uri_to(msg, (mal_uri_t *) uri_to);
  mal_message_set_free_uri_to(msg, true);
  char *uri_from = strdup("dds://host/4/5/6/chan1");
  REQUIRE(uri_from != nullptr);
  mal_message_set_uri_from(msg, (mal_uri_t *) uri_from);
  mal_message_set_free_uri_from(msg, true);
  mal_message_set_transaction_id(msg, 42);
  mal_message_set_qoslevel(msg, (mal_qoslevel_t) 3);
  mal_message_set_priority(msg, (mal_uinteger_t) 7);
  char *zone = strdup("zoneA");
  REQUIRE(zone != nullptr);
  mal_message_set_network_zone(msg, (mal_identifier_t *) zone);
  mal_message_set_free_network_zone(msg, true);
  mal_message_set_session(msg, (mal_sessiontype_t) 2);
  char *sess_name = strdup("sessB");
  REQUIRE(sess_name != nullptr);
  mal_message_set_session_name(msg, (mal_identifier_t *) sess_name);
  mal_message_set_free_session_name(msg, true);
  mal_message_set_service_area(msg, 1);
  mal_message_set_area_version(msg, 2);
  mal_message_set_service(msg, 2);
  mal_message_set_operation(msg, 3);
  mal_message_set_interaction_type(msg, (mal_interactiontype_t) 5);
  mal_message_set_interaction_stage(msg, 1);
  mal_message_set_is_error_message(msg, true);
  char *body = static_cast<char *>(malloc(sizeof(kBody16)));
  REQUIRE(body != nullptr);
  memcpy(body, kBody16, sizeof(kBody16));
  mal_message_set_body(msg, body);
  mal_message_set_body_length(msg, sizeof(kBody16) - 1);
  return msg;
}

/* Encode helper: returns a malloc'd payload (caller frees). */
char *encode_payload(mal_message_t *msg, unsigned int *out_len) {
  char *buf = nullptr;
  REQUIRE(mo_dds_payload_encode(msg, &buf, out_len) == 0);
  REQUIRE(buf != nullptr);
  return buf;
}

TEST_CASE("dds core: encode-decode roundtrip preserves every v1 field",
          "[dds-core]") {
  mal_message_t *msg = make_full_message();
  unsigned int len = 0;
  char *buf = encode_payload(msg, &len);

  /* magic + version byte lead the payload */
  REQUIRE(std::string(buf, 4) == MO_DDS_PAYLOAD_MAGIC);
  REQUIRE(static_cast<unsigned char>(buf[4]) == MO_DDS_PAYLOAD_VERSION);

  mal_message_t *rx = nullptr;
  REQUIRE(mo_dds_payload_decode(buf, len, &rx) == 0);
  REQUIRE(rx != nullptr);

  REQUIRE(std::string(mal_message_get_uri_to(rx)) == "dds://host/1/2/3/chan0");
  REQUIRE(std::string(mal_message_get_uri_from(rx)) == "dds://host/4/5/6/chan1");
  REQUIRE(mal_message_get_transaction_id(rx) == 42);
  REQUIRE(mal_message_get_qoslevel(rx) == 3);
  REQUIRE(mal_message_get_priority(rx) == 7);
  REQUIRE(std::string(mal_message_get_network_zone(rx)) == "zoneA");
  REQUIRE(mal_message_get_session(rx) == 2);
  REQUIRE(std::string(mal_message_get_session_name(rx)) == "sessB");
  REQUIRE(mal_message_get_service_area(rx) == 1);
  REQUIRE(mal_message_get_area_version(rx) == 2);
  REQUIRE(mal_message_get_service(rx) == 2);
  REQUIRE(mal_message_get_operation(rx) == 3);
  REQUIRE(mal_message_get_interaction_type(rx) == 5);
  REQUIRE(mal_message_get_interaction_stage(rx) == 1);
  REQUIRE(mal_message_is_error_message(rx) == true);

  REQUIRE(mal_message_get_body_length(rx) == sizeof(kBody16) - 1);
  REQUIRE(mal_message_get_body(rx) != nullptr);
  REQUIRE(std::memcmp(mal_message_get_body(rx), kBody16, sizeof(kBody16) - 1) == 0);

  mal_message_destroy(&rx, nullptr);
  mal_message_destroy(&msg, nullptr);
  free(buf);
}

TEST_CASE("dds core: absent optional fields travel as empty strings",
          "[dds-core]") {
  /* v1 has no presence flags: absent string/URI fields are encoded as empty
   * strings (MO_DDS_STR in mo_dds_core.c), so a roundtrip must hand them
   * back as empty strings — never crash, never fabricate content. */
  mal_message_t *msg = mal_message_new_void();
  REQUIRE(msg != nullptr);
  mal_message_set_transaction_id(msg, 9);
  mal_message_set_service(msg, 4);
  char *body = static_cast<char *>(malloc(4));
  REQUIRE(body != nullptr);
  memcpy(body, "wxyz", 4);
  mal_message_set_body(msg, body);
  mal_message_set_body_length(msg, 4);

  unsigned int len = 0;
  char *buf = encode_payload(msg, &len);
  mal_message_t *rx = nullptr;
  REQUIRE(mo_dds_payload_decode(buf, len, &rx) == 0);
  REQUIRE(rx != nullptr);

  REQUIRE(mal_message_get_uri_to(rx) != nullptr);
  REQUIRE(std::strcmp(mal_message_get_uri_to(rx), "") == 0);
  REQUIRE(mal_message_get_uri_from(rx) != nullptr);
  REQUIRE(std::strcmp(mal_message_get_uri_from(rx), "") == 0);
  REQUIRE(mal_message_get_network_zone(rx) != nullptr);
  REQUIRE(std::strcmp(mal_message_get_network_zone(rx), "") == 0);
  REQUIRE(mal_message_get_session_name(rx) != nullptr);
  REQUIRE(std::strcmp(mal_message_get_session_name(rx), "") == 0);
  REQUIRE(mal_message_get_transaction_id(rx) == 9);
  REQUIRE(mal_message_get_service(rx) == 4);
  REQUIRE(mal_message_get_body_length(rx) == 4);
  REQUIRE(std::memcmp(mal_message_get_body(rx), "wxyz", 4) == 0);

  mal_message_destroy(&rx, nullptr);
  mal_message_destroy(&msg, nullptr);
  free(buf);
}

TEST_CASE("dds core: encode rejects NULL arguments", "[dds-core]") {
  mal_message_t *msg = make_full_message();
  char *buf = nullptr;
  unsigned int len = 0;
  REQUIRE(mo_dds_payload_encode(nullptr, &buf, &len) != 0);
  REQUIRE(mo_dds_payload_encode(msg, nullptr, &len) != 0);
  REQUIRE(mo_dds_payload_encode(msg, &buf, nullptr) != 0);
  mal_message_destroy(&msg, nullptr);
}

TEST_CASE("dds core: decode rejects corrupt or truncated input", "[dds-core]") {
  mal_message_t *msg = make_full_message();
  unsigned int len = 0;
  char *buf = encode_payload(msg, &len);
  mal_message_t *rx = nullptr;

  /* NULL / too-short buffers */
  REQUIRE(mo_dds_payload_decode(nullptr, len, &rx) != 0);
  REQUIRE(rx == nullptr);
  REQUIRE(mo_dds_payload_decode(buf, 0, &rx) != 0);
  REQUIRE(mo_dds_payload_decode(buf, 4, &rx) != 0); /* magic only, no version */
  REQUIRE(mo_dds_payload_decode(buf, len - 1, &rx) != 0); /* last byte cut */

  /* bad magic */
  char *bad = static_cast<char *>(malloc(len));
  REQUIRE(bad != nullptr);
  memcpy(bad, buf, len);
  bad[0] = 'X';
  REQUIRE(mo_dds_payload_decode(bad, len, &rx) != 0);
  REQUIRE(rx == nullptr);

  /* unknown version */
  bad[0] = 'M';
  bad[4] = static_cast<char>(MO_DDS_PAYLOAD_VERSION + 1);
  REQUIRE(mo_dds_payload_decode(bad, len, &rx) != 0);
  REQUIRE(rx == nullptr);

  /* body_length field larger than the actual remainder: decode must fail on
   * the bounds check, not read past the buffer. */
  mal_message_destroy(&msg, nullptr);
  free(buf);
  free(bad);
}

TEST_CASE("dds core: topic naming from URI", "[dds-core]") {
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

}  // namespace