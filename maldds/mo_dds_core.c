/*
 * mo_dds_core — MAL message <-> byte payload codec (B-021).
 * See mo_dds_core.h for the v1 contract. Pure malbinary, no transport.
 *
 * MIT — mo_dds_app
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "momaldds/mo_dds_core.h"
#include "mal.h"
#include "mal_message.h"
#include "malbinary_encoder.h"
#include "malbinary_decoder.h"

#define MO_DFS_FAIL(rc, ...) \
  do { \
    (void) fprintf(stderr, "mo_dds_core: " __VA_ARGS__); \
    (void) fprintf(stderr, "\n"); \
    return (rc); \
  } while (0)

/* mal_string_get_char_count() calls strlen() directly, so a NULL string/URI
 * field would crash the encoder. The v1 envelope encodes every header field
 * unconditionally (no presence flags), therefore an absent string/URI is sent
 * as an empty string. The static buffer is only ever read by the encoder. */
static char mo_dds_empty_str[1] = { '\0' };
#define MO_DDS_STR(s) ((s) != NULL ? (s) : mo_dds_empty_str)

/* Chunk frame (B-022 sub-step 2) uses big-endian u32 fields; the helpers
 * are ours, not the vendor's — the frame is a mo_dds_app contract. */
static void mo_dds_put_u32be(char *p, uint32_t v) {
  p[0] = (char) (v >> 24);
  p[1] = (char) (v >> 16);
  p[2] = (char) (v >> 8);
  p[3] = (char) v;
}

static uint32_t mo_dds_get_u32be(const char *p) {
  return ((uint32_t) (unsigned char) p[0] << 24) |
         ((uint32_t) (unsigned char) p[1] << 16) |
         ((uint32_t) (unsigned char) p[2] << 8) |
         ((uint32_t) (unsigned char) p[3]);
}

/* Two-pass malbinary: first size the variable-length header (incl. the
 * body_length uinteger), then write it into the pre-sized buffer.
 * NOTE the malbinary argument orders differ between the two function families:
 *   add_*_encoding_length(self, value, cursor)   -- value BEFORE cursor
 *   encode_*(self, cursor, value)                -- cursor BEFORE value
 * (verified against ccsdsmo_malc_plusdds/malbinary/include/*.h). */
static int size_header(mal_encoder_t *enc, mal_message_t *msg,
                       unsigned int body_len, malbinary_cursor_t *cur) {
  int rc;
  rc = malbinary_encoder_add_uri_encoding_length(enc,
      (mal_uri_t *) MO_DDS_STR(mal_message_get_uri_to(msg)), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uri_encoding_length(enc,
      (mal_uri_t *) MO_DDS_STR(mal_message_get_uri_from(msg)), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uinteger_encoding_length(enc,
      (mal_uinteger_t) mal_message_get_transaction_id(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uoctet_encoding_length(enc,
      (mal_uoctet_t) mal_message_get_qoslevel(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uinteger_encoding_length(enc,
      mal_message_get_priority(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_string_encoding_length(enc,
      (mal_string_t *) MO_DDS_STR(mal_message_get_network_zone(msg)), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uoctet_encoding_length(enc,
      (mal_uoctet_t) mal_message_get_session(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_string_encoding_length(enc,
      (mal_string_t *) MO_DDS_STR(mal_message_get_session_name(msg)), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_ushort_encoding_length(enc,
      mal_message_get_service_area(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uoctet_encoding_length(enc,
      mal_message_get_area_version(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_ushort_encoding_length(enc,
      mal_message_get_service(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_ushort_encoding_length(enc,
      mal_message_get_operation(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uoctet_encoding_length(enc,
      (mal_uoctet_t) mal_message_get_interaction_type(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_uoctet_encoding_length(enc,
      mal_message_get_interaction_stage(msg), cur);
  if (rc) return rc;
  rc = malbinary_encoder_add_boolean_encoding_length(enc,
      (mal_boolean_t) mal_message_is_error_message(msg), cur);
  if (rc) return rc;
  return malbinary_encoder_add_uinteger_encoding_length(enc, body_len, cur);
}

int mo_dds_payload_encode(mal_message_t *msg, char **out,
                          unsigned int *out_len) {
  mal_encoder_t *enc;
  malbinary_cursor_t cur;
  char *buf;
  unsigned int body_len;
  unsigned int header_len;
  int rc;

  /* Argument check BEFORE any dereference: msg is read by
   * mal_message_get_body_length() below, so the guard must come first
   * (B-022 guard test caught a SIGSEGV when the check sat after it). */
  if (!msg || !out || !out_len) {
    return -1;
  }
  enc = malbinary_encoder_new(true);
  if (!enc) {
    return -1;
  }
  body_len = mal_message_get_body_length(msg);

  /* Pass 1: size the header into a reset cursor (body_length accumulates). */
  malbinary_cursor_reset(&cur);
  rc = size_header(enc, msg, body_len, &cur);
  if (rc) {
    free(enc);
    MO_DFS_FAIL(-1, "header sizing failed (%d)", rc);
  }
  header_len = (unsigned int) malbinary_cursor_get_length(&cur);
  buf = (char *) malloc(5 + header_len + body_len);
  if (!buf) {
    free(enc);
    MO_DFS_FAIL(-1, "payload alloc failed");
  }
  memcpy(buf, MO_DDS_PAYLOAD_MAGIC, 4);
  buf[4] = (char) MO_DDS_PAYLOAD_VERSION;

  /* Pass 2: encode the header into the pre-sized buffer (cursor BEFORE value). */
  malbinary_cursor_init(&cur, buf + 5, header_len, 0);
  rc = malbinary_encoder_encode_uri(enc, &cur,
      (mal_uri_t *) MO_DDS_STR(mal_message_get_uri_to(msg)));
  if (!rc) rc = malbinary_encoder_encode_uri(enc, &cur,
      (mal_uri_t *) MO_DDS_STR(mal_message_get_uri_from(msg)));
  if (!rc) rc = malbinary_encoder_encode_uinteger(enc, &cur,
      (mal_uinteger_t) mal_message_get_transaction_id(msg));
  if (!rc) rc = malbinary_encoder_encode_uoctet(enc, &cur,
      (mal_uoctet_t) mal_message_get_qoslevel(msg));
  if (!rc) rc = malbinary_encoder_encode_uinteger(enc, &cur,
      mal_message_get_priority(msg));
  if (!rc) rc = malbinary_encoder_encode_string(enc, &cur,
      (mal_string_t *) MO_DDS_STR(mal_message_get_network_zone(msg)));
  if (!rc) rc = malbinary_encoder_encode_uoctet(enc, &cur,
      (mal_uoctet_t) mal_message_get_session(msg));
  if (!rc) rc = malbinary_encoder_encode_string(enc, &cur,
      (mal_string_t *) MO_DDS_STR(mal_message_get_session_name(msg)));
  if (!rc) rc = malbinary_encoder_encode_ushort(enc, &cur,
      mal_message_get_service_area(msg));
  if (!rc) rc = malbinary_encoder_encode_uoctet(enc, &cur,
      mal_message_get_area_version(msg));
  if (!rc) rc = malbinary_encoder_encode_ushort(enc, &cur,
      mal_message_get_service(msg));
  if (!rc) rc = malbinary_encoder_encode_ushort(enc, &cur,
      mal_message_get_operation(msg));
  if (!rc) rc = malbinary_encoder_encode_uoctet(enc, &cur,
      (mal_uoctet_t) mal_message_get_interaction_type(msg));
  if (!rc) rc = malbinary_encoder_encode_uoctet(enc, &cur,
      mal_message_get_interaction_stage(msg));
  if (!rc) rc = malbinary_encoder_encode_boolean(enc, &cur,
      (mal_boolean_t) mal_message_is_error_message(msg));
  if (!rc) rc = malbinary_encoder_encode_uinteger(enc, &cur, body_len);
  if (rc) {
    free(enc);
    free(buf);
    MO_DFS_FAIL(-1, "header encode failed (%d)", rc);
  }
  if (body_len && mal_message_get_body(msg)) {
    memcpy(buf + 5 + header_len, mal_message_get_body(msg), body_len);
  }
  free(enc);
  /* Chunk layer (B-022 sub-step 2): the v1 envelope is built above and is
   * preserved byte-for-byte; oversized envelopes travel inside a MODC frame
   * whose chunks are contiguous slices of it (frame == 17 + v1_len). The
   * threshold is a named constant here; B-042 moves it to the router config. */
  {
    unsigned int v1_len = 5 + header_len + body_len;
    if (v1_len > MO_DDS_CHUNK_THRESHOLD) {
      uint32_t count = (uint32_t) (((uint64_t) v1_len +
                                    MO_DDS_CHUNK_THRESHOLD - 1) /
                                   MO_DDS_CHUNK_THRESHOLD);
      char *frame = (char *) malloc(17 + (size_t) v1_len);
      if (!frame) {
        free(buf);
        MO_DFS_FAIL(-1, "chunk frame alloc failed");
      }
      memcpy(frame, MO_DDS_CHUNK_MAGIC, 4);
      frame[4] = (char) MO_DDS_CHUNK_VERSION;
      mo_dds_put_u32be(frame + 5, v1_len);
      mo_dds_put_u32be(frame + 9, MO_DDS_CHUNK_THRESHOLD);
      mo_dds_put_u32be(frame + 13, count);
      memcpy(frame + 17, buf, v1_len);
      free(buf);
      *out = frame;
      *out_len = 17 + v1_len;
      return 0;
    }
  }
  *out = buf;
  *out_len = 5 + header_len + body_len;
  return 0;
}

static int decode_v1(const char *in, unsigned int in_len,
                     mal_message_t **out) {
  mal_decoder_t *dec;
  malbinary_cursor_t cur;
  mal_message_t *msg;
  char *uri_to = NULL;
  char *uri_from = NULL;
  char *zone = NULL;
  char *session_name = NULL;
  unsigned int body_len = 0;
  mal_uinteger_t tid = 0;
  mal_uoctet_t u8 = 0;
  mal_ushort_t u16 = 0;
  bool bval = false;
  const char *body;
  char *body_copy;
  int rc;

  if (!out) {
    return -1;
  }
  *out = NULL;
  if (!in || in_len < 5 || memcmp(in, MO_DDS_PAYLOAD_MAGIC, 4) != 0 ||
      (unsigned char) in[4] != MO_DDS_PAYLOAD_VERSION) {
    MO_DFS_FAIL(-1, "bad magic/version");
  }
  msg = mal_message_new_void();
  if (!msg) MO_DFS_FAIL(-1, "mal_message_new_void failed");
  dec = malbinary_decoder_new(true);
  if (!dec) {
    mal_message_destroy(&msg, NULL);
    MO_DFS_FAIL(-1, "malbinary_decoder_new failed");
  }
  malbinary_cursor_init(&cur, (char *) (in + 5), (unsigned int) (in_len - 5), 0);
  rc = malbinary_decoder_decode_uri(dec, &cur, &uri_to);
  if (!rc) rc = malbinary_decoder_decode_uri(dec, &cur, &uri_from);
  if (!rc) rc = malbinary_decoder_decode_uinteger(dec, &cur, &tid);
  if (!rc) rc = malbinary_decoder_decode_uoctet(dec, &cur, &u8);
  if (!rc) {
    mal_message_set_transaction_id(msg, (long) tid);
    mal_message_set_qoslevel(msg, (mal_qoslevel_t) u8);
  }
  if (!rc) rc = malbinary_decoder_decode_uinteger(dec, &cur, &tid);
  if (!rc) mal_message_set_priority(msg, tid);
  if (!rc) rc = malbinary_decoder_decode_string(dec, &cur, &zone);
  if (!rc) rc = malbinary_decoder_decode_uoctet(dec, &cur, &u8);
  if (!rc) mal_message_set_session(msg, (mal_sessiontype_t) u8);
  if (!rc) rc = malbinary_decoder_decode_string(dec, &cur, &session_name);
  if (!rc) rc = malbinary_decoder_decode_ushort(dec, &cur, &u16);
  if (!rc) mal_message_set_service_area(msg, u16);
  if (!rc) rc = malbinary_decoder_decode_uoctet(dec, &cur, &u8);
  if (!rc) mal_message_set_area_version(msg, u8);
  if (!rc) rc = malbinary_decoder_decode_ushort(dec, &cur, &u16);
  if (!rc) mal_message_set_service(msg, u16);
  if (!rc) rc = malbinary_decoder_decode_ushort(dec, &cur, &u16);
  if (!rc) mal_message_set_operation(msg, u16);
  if (!rc) rc = malbinary_decoder_decode_uoctet(dec, &cur, &u8);
  if (!rc) mal_message_set_interaction_type(msg, (mal_interactiontype_t) u8);
  if (!rc) rc = malbinary_decoder_decode_uoctet(dec, &cur, &u8);
  if (!rc) mal_message_set_interaction_stage(msg, u8);
  if (!rc) rc = malbinary_decoder_decode_boolean(dec, &cur, &bval);
  if (!rc) mal_message_set_is_error_message(msg, bval);
  if (!rc) rc = malbinary_decoder_decode_uinteger(dec, &cur, &body_len);
  if (rc) {
    goto fail;
  }
  if ((unsigned long) malbinary_cursor_get_offset(&cur) + body_len >
      (unsigned long) in_len - 5) {
    rc = -1;
    goto fail;
  }
  body = in + 5 + malbinary_cursor_get_offset(&cur);
  body_copy = (char *) malloc(body_len ? body_len : 1);
  if (!body_copy) {
    rc = -1;
    goto fail;
  }
  memcpy(body_copy, body, body_len);
  mal_message_set_body(msg, body_copy);
  mal_message_set_body_length(msg, body_len);
  if (uri_to) {
    mal_message_set_uri_to(msg, (mal_uri_t *) uri_to);
    mal_message_set_free_uri_to(msg, true);
  }
  if (uri_from) {
    mal_message_set_uri_from(msg, (mal_uri_t *) uri_from);
    mal_message_set_free_uri_from(msg, true);
  }
  if (zone) {
    mal_message_set_network_zone(msg, (mal_identifier_t *) zone);
    mal_message_set_free_network_zone(msg, true);
  }
  if (session_name) {
    mal_message_set_session_name(msg, (mal_identifier_t *) session_name);
    mal_message_set_free_session_name(msg, true);
  }
  free(dec);
  *out = msg;
  return 0;
fail:
  free(uri_to);
  free(uri_from);
  free(zone);
  free(session_name);
  free(dec);
  mal_message_destroy(&msg, NULL);
  *out = NULL;
  return -1;
}

/* Chunk frame (B-022 sub-step 2): validate the outer geometry, then hand the
 * inner bytes to the v1 decoder. The chunks are contiguous slices of the v1
 * envelope, so the frame data IS the v1 bytes — reassembly is a bounds-
 * checked pass-through, no copy needed. Every declared field is validated
 * before the pass-through: zero sizes, inconsistent coverage (chunks cannot
 * reach v1_len), a non-minimal count (an empty trailing chunk) and a length
 * that does not match 17 + v1_len are all corrupt input. */
static int decode_chunk_frame(const char *in, unsigned int in_len,
                              mal_message_t **out) {
  uint32_t v1_len, chunk_size, count;
  if (in_len < 17) {
    MO_DFS_FAIL(-1, "chunk frame too short");
  }
  if ((unsigned char) in[4] != MO_DDS_CHUNK_VERSION) {
    MO_DFS_FAIL(-1, "chunk frame bad version");
  }
  v1_len = mo_dds_get_u32be(in + 5);
  chunk_size = mo_dds_get_u32be(in + 9);
  count = mo_dds_get_u32be(in + 13);
  if (chunk_size == 0 || count == 0 || v1_len < 5) {
    MO_DFS_FAIL(-1, "chunk frame zero/short fields");
  }
  if ((uint64_t) chunk_size * count < v1_len ||
      (uint64_t) chunk_size * (count - 1) >= v1_len) {
    MO_DFS_FAIL(-1, "chunk geometry inconsistent with v1_len");
  }
  if ((uint64_t) in_len != 17ull + v1_len) {
    MO_DFS_FAIL(-1, "chunk frame length mismatch");
  }
  return decode_v1(in + 17, v1_len, out);
}

int mo_dds_payload_decode(const char *in, unsigned int in_len,
                          mal_message_t **out) {
  if (!out) {
    return -1;
  }
  *out = NULL;
  if (!in || in_len < 5) {
    return -1;
  }
  if (memcmp(in, MO_DDS_PAYLOAD_MAGIC, 4) == 0) {
    return decode_v1(in, in_len, out);
  }
  if (memcmp(in, MO_DDS_CHUNK_MAGIC, 4) == 0) {
    return decode_chunk_frame(in, in_len, out);
  }
  MO_DFS_FAIL(-1, "bad magic");
}

/* Contract (mo_dds_core.h): "MO_" + the full path after the authority, with
 * every non [A-Za-z0-9.] character (including '/') mapped to '_'.
 * dds://host:7/1/2/3/chan0 -> MO_1_2_3_chan0 ; dds://host/chan0 -> MO_chan0. */
char *mo_dds_topic_from_uri(const char *uri) {
  const char *p;
  const char *scheme_end;
  char *topic;
  char *dst;
  size_t n;

  if (!uri) {
    return NULL;
  }
  scheme_end = strstr(uri, "://");
  if (scheme_end) {
    p = strchr(scheme_end + 3, '/');
  } else {
    p = strchr(uri, '/');
  }
  if (!p || p[1] == '\0') {
    return NULL;
  }
  p += 1; /* skip the leading '/': it is the separator, not path content */
  n = strlen(p) + 1;
  topic = (char *) malloc(3 + n);
  if (!topic) {
    return NULL;
  }
  memcpy(topic, "MO_", 3);
  for (dst = topic + 3; *p; p++, dst++) {
    *dst = ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9') || *p == '.')
        ? *p
        : '_';
  }
  *dst = '\0';
  return topic;
}
