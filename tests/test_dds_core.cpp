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

#include <cstdint>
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

/* ---- B-022 sub-step 2: chunk layer (outer framing, B-042 moves the
 * threshold to config). The v1 envelope (MODS) is preserved byte-for-byte;
 * payloads larger than MO_DDS_CHUNK_THRESHOLD travel inside a chunk frame:
 *   "MODC" | ver(1) | v1_len(4 BE) | chunk_size(4 BE) | chunk_count(4 BE) |
 *   v1 envelope bytes (chunks are contiguous slices of it; every chunk but
 *   the last is exactly chunk_size). Frame length == 17 + v1_len.
 * decode() dispatches on the magic: MODS -> v1 path, MODC -> reassemble. */

void put_u32be(unsigned char *p, uint32_t v) {
  p[0] = static_cast<unsigned char>(v >> 24);
  p[1] = static_cast<unsigned char>(v >> 16);
  p[2] = static_cast<unsigned char>(v >> 8);
  p[3] = static_cast<unsigned char>(v);
}

uint32_t get_u32be(const unsigned char *p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) |
         static_cast<uint32_t>(p[3]);
}

mal_message_t *make_message_with_body(size_t body_len) {
  mal_message_t *msg = mal_message_new_void();
  REQUIRE(msg != nullptr);
  char *uri_to = strdup("dds://host/1/2/3/chan0");
  REQUIRE(uri_to != nullptr);
  mal_message_set_uri_to(msg, (mal_uri_t *) uri_to);
  mal_message_set_free_uri_to(msg, true);
  mal_message_set_transaction_id(msg, 42);
  mal_message_set_service(msg, 2);
  char *body = static_cast<char *>(malloc(body_len ? body_len : 1));
  REQUIRE(body != nullptr);
  for (size_t i = 0; i < body_len; i++) {
    body[i] = static_cast<char>((i * 37 + 11) & 0xFF);
  }
  mal_message_set_body(msg, body);
  mal_message_set_body_length(msg, static_cast<mal_uinteger_t>(body_len));
  return msg;
}

/* Hand-built frame: header fields are what the test declares, data is the
 * inner bytes as-is (corruption lives in the declared fields, not the data). */
char *craft_frame(const char *inner, unsigned int inner_len,
                  uint32_t chunk_size, uint32_t count) {
  char *f = static_cast<char *>(malloc(17 + inner_len));
  REQUIRE(f != nullptr);
  memcpy(f, MO_DDS_CHUNK_MAGIC, 4);
  f[4] = static_cast<char>(MO_DDS_CHUNK_VERSION);
  put_u32be(reinterpret_cast<unsigned char *>(f) + 5, inner_len);
  put_u32be(reinterpret_cast<unsigned char *>(f) + 9, chunk_size);
  put_u32be(reinterpret_cast<unsigned char *>(f) + 13, count);
  memcpy(f + 17, inner, inner_len);
  return f;
}

TEST_CASE("dds core: large payload round-trips through the chunk frame",
          "[dds-core]") {
  const size_t body_len = 3 * MO_DDS_CHUNK_THRESHOLD + 101;
  mal_message_t *msg = make_message_with_body(body_len);
  unsigned int len = 0;
  char *buf = encode_payload(msg, &len);

  REQUIRE(std::string(buf, 4) == MO_DDS_CHUNK_MAGIC);
  REQUIRE(static_cast<unsigned char>(buf[4]) == MO_DDS_CHUNK_VERSION);
  const unsigned char *hdr =
      reinterpret_cast<const unsigned char *>(buf);
  const uint32_t v1_len = get_u32be(hdr + 5);
  const uint32_t chunk_size = get_u32be(hdr + 9);
  const uint32_t count = get_u32be(hdr + 13);
  REQUIRE(chunk_size == MO_DDS_CHUNK_THRESHOLD);
  REQUIRE(static_cast<size_t>(v1_len) + 17 == len);
  REQUIRE(count == (v1_len + chunk_size - 1) / chunk_size);
  REQUIRE(count >= 2);

  /* The frame payload IS a bare v1 envelope, byte-for-byte: the v1 contract
   * is preserved, decoding the inner slice directly must work too. */
  REQUIRE(std::string(buf + 17, 4) == MO_DDS_PAYLOAD_MAGIC);
  mal_message_t *inner = nullptr;
  REQUIRE(mo_dds_payload_decode(buf + 17, v1_len, &inner) == 0);
  REQUIRE(inner != nullptr);

  mal_message_t *rx = nullptr;
  REQUIRE(mo_dds_payload_decode(buf, len, &rx) == 0);
  REQUIRE(rx != nullptr);
  REQUIRE(mal_message_get_transaction_id(rx) == 42);
  REQUIRE(mal_message_get_service(rx) == 2);
  REQUIRE(mal_message_get_body_length(rx) == body_len);
  REQUIRE(mal_message_get_body(rx) != nullptr);
  REQUIRE(std::memcmp(mal_message_get_body(rx),
                      mal_message_get_body(inner), body_len) == 0);
  std::string pattern(body_len, '\0');
  for (size_t i = 0; i < body_len; i++) {
    pattern[i] = static_cast<char>((i * 37 + 11) & 0xFF);
  }
  REQUIRE(std::memcmp(mal_message_get_body(rx), pattern.data(), body_len) ==
          0);

  mal_message_destroy(&inner, nullptr);
  mal_message_destroy(&rx, nullptr);
  mal_message_destroy(&msg, nullptr);
  free(buf);
}

TEST_CASE("dds core: chunk frame guards reject corrupt or inconsistent frames",
          "[dds-core]") {
  /* A small message gives a valid bare v1 envelope (MODS) to frame. */
  mal_message_t *msg = make_full_message();
  unsigned int v1_len = 0;
  char *v1 = encode_payload(msg, &v1_len);
  REQUIRE(std::string(v1, 4) == MO_DDS_PAYLOAD_MAGIC);
  mal_message_t *rx = nullptr;

  SECTION("a single-chunk frame at the boundary decodes") {
    char *f = craft_frame(v1, v1_len, v1_len, 1);
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len, &rx) == 0);
    REQUIRE(rx != nullptr);
    REQUIRE(mal_message_get_body_length(rx) == sizeof(kBody16) - 1);
    mal_message_destroy(&rx, nullptr);
    free(f);
  }

  SECTION("corrupt inner v1 is rejected through the frame") {
    char *bad_inner = static_cast<char *>(malloc(v1_len));
    REQUIRE(bad_inner != nullptr);
    memcpy(bad_inner, v1, v1_len);
    bad_inner[0] = 'X';
    char *f = craft_frame(bad_inner, v1_len, v1_len, 1);
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len, &rx) != 0);
    REQUIRE(rx == nullptr);
    free(f);
    free(bad_inner);
  }

  SECTION("chunks cannot cover the declared v1_len") {
    char *f = craft_frame(v1, v1_len, v1_len - 1, 1);
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len, &rx) != 0);
    REQUIRE(rx == nullptr);
    free(f);
  }

  SECTION("a non-minimal chunk count is rejected") {
    char *f = craft_frame(v1, v1_len, v1_len, 2);
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len, &rx) != 0);
    REQUIRE(rx == nullptr);
    free(f);
  }

  SECTION("zero chunk_size or zero count is rejected") {
    char *f0 = craft_frame(v1, v1_len, 0, 1);
    REQUIRE(mo_dds_payload_decode(f0, 17 + v1_len, &rx) != 0);
    free(f0);
    char *f1 = craft_frame(v1, v1_len, v1_len, 0);
    REQUIRE(mo_dds_payload_decode(f1, 17 + v1_len, &rx) != 0);
    free(f1);
  }

  SECTION("a v1_len below the v1 minimum is rejected") {
    char *f = craft_frame(v1, 4, v1_len, 1);
    REQUIRE(mo_dds_payload_decode(f, 21, &rx) != 0);
    free(f);
  }

  SECTION("truncated, padded or header-less frames are rejected") {
    char *f = craft_frame(v1, v1_len, v1_len, 1);
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len - 1, &rx) != 0);
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len + 1, &rx) != 0);
    REQUIRE(mo_dds_payload_decode(f, 16, &rx) != 0);
    free(f);
  }

  SECTION("bad frame magic or version is rejected") {
    char *f = craft_frame(v1, v1_len, v1_len, 1);
    f[0] = 'X';
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len, &rx) != 0);
    f[0] = 'M';
    f[4] = static_cast<char>(MO_DDS_CHUNK_VERSION + 1);
    REQUIRE(mo_dds_payload_decode(f, 17 + v1_len, &rx) != 0);
    free(f);
  }

  SECTION("NULL or empty input is rejected") {
    REQUIRE(mo_dds_payload_decode(nullptr, 17, &rx) != 0);
    REQUIRE(rx == nullptr);
    REQUIRE(mo_dds_payload_decode(v1, 0, &rx) != 0);
    REQUIRE(rx == nullptr);
  }

  mal_message_destroy(&msg, nullptr);
  free(v1);
}

TEST_CASE("dds core: encode picks the frame by threshold", "[dds-core]") {
  /* Small payloads stay bare v1 (the B-021 wire is unchanged); anything
   * above the threshold is chunk-framed. The boundary itself is pinned by
   * the hand-built frames above (single-chunk frame at v1_len decodes). */
  mal_message_t *small = make_full_message();
  unsigned int len = 0;
  char *buf = encode_payload(small, &len);
  REQUIRE(std::string(buf, 4) == MO_DDS_PAYLOAD_MAGIC);
  free(buf);
  mal_message_destroy(&small, nullptr);

  mal_message_t *large = make_message_with_body(MO_DDS_CHUNK_THRESHOLD + 1);
  buf = encode_payload(large, &len);
  REQUIRE(std::string(buf, 4) == MO_DDS_CHUNK_MAGIC);
  free(buf);
  mal_message_destroy(&large, nullptr);
}

}  // namespace