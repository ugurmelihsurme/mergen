/*
 * mo_dds_core — MAL message <-> byte payload codec + topic naming (B-021).
 *
 * Transport-agnostic: knows nothing about DDS or ZMQ. The Cyclone backend
 * (B-021) and, later, the Fast DDS backend (B-031) both carry the same
 * payload, so a reader and a writer always agree.
 *
 * Payload contract v1:
 *   magic "MODS" (4) | version (1, =1) |
 *   uri_to | uri_from |                    (malbinary uri)
 *   transaction_id (uinteger) |
 *   qoslevel | priority |                  (uoctet | uinteger)
 *   network_zone | session | session_name | (string, empty = absent)
 *   service_area | area_version | service | operation | (ushort/uoctet/ushort/ushort)
 *   interaction_type | interaction_stage | is_error |   (uoctet | uoctet | boolean)
 *   body_length (uinteger) | body
 * v1 does not carry authentication_id (v2, see B-022).
 *
 * MIT — mo_dds_app
 */
#ifndef MO_DDS_CORE_H_INCLUDED
#define MO_DDS_CORE_H_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

#include "mal.h"
#include "malbinary.h"

#define MO_DDS_PAYLOAD_MAGIC   "MODS"
#define MO_DDS_PAYLOAD_VERSION 1u

/* Encode a MAL message into a malloc'd buffer (caller frees).
 * Returns 0 on success, negative on error. */
int mo_dds_payload_encode(mal_message_t *msg, char **out, unsigned int *out_len);

/* Decode a payload into a fresh mal_message_t (caller destroys it with
 * mal_message_destroy(msg, NULL) after taking ownership of the uris via
 * mal_message_set_free_uri_* — the decoded message owns its strings).
 * Returns 0 on success, negative on error. */
int mo_dds_payload_decode(const char *in, unsigned int in_len, mal_message_t **out);

/* Map a MAL URI to a DDS topic name (malloc'd, caller frees). "MO_" prefix +
 * sanitized path, e.g. dds://host:7/1/2/3/chan0 -> MO_1_2_3_chan0. NULL on
 * input without a path. */
char *mo_dds_topic_from_uri(const char *uri);

#ifdef __cplusplus
}
#endif

#endif /* MO_DDS_CORE_H_INCLUDED */
