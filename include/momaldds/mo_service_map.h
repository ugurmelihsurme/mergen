/*
 * mo_service_map — resolves a MAL endpoint URI to the socket port a process
 * actually listens on. Pure string logic (no transport, no allocation) so it
 * can be unit-tested directly (tests/test_service_map.cpp).
 *
 * Transports whose default URI mapping derives the socket port from the MAL
 * URI port alone (malzmq) loop cross-process traffic back into the sender
 * when several endpoints share one canonical base port; the map gives each
 * endpoint its real port. Phase-2c policy file (mo_dds_router.json) will
 * replace this quick option.
 *
 * MIT — mo_dds_app
 */
#ifndef MO_SERVICE_MAP_H_INCLUDED
#define MO_SERVICE_MAP_H_INCLUDED

#include <stddef.h> /* size_t */

#ifdef __cplusplus
extern "C" {
#endif

/* Map entries: "<uri>=<port>" strings (e.g.
 * "malzmtp://localhost:6666/pubsub_app/broker=6700"), NULL-terminated array
 * or NULL. The '=' separator is required: a service path may itself end in
 * digits, which a bare "<uri><port>" concatenation would swallow.
 * The URI port is ignored when an entry matches — matching uses the URI path
 * ("pubsub_app/broker"), so an endpoint keeps its route even when the
 * canonical port differs from the bound port. */
typedef const char *const *mo_service_map_t;

/* Path part of a MAL URI: "malzmtp://host:port/app/service" -> "app/service"
 * (trailing '/' ignored). `n` bounds the input (the entry form carries the
 * port right after the URI, so the caller passes a length, not a C string).
 * Returns a pointer into `uri` and writes its length to `len_out`. A URI with
 * no path part yields the empty string. */
const char *mo_uri_path_n(const char *uri, size_t n, size_t *len_out);

/* 1 when both paths are non-empty and equal, else 0. */
int mo_uri_path_equal(const char *a, size_t alen, const char *b, size_t blen);

/* 1 when `entry` is a usable "<uri>=<port>" map line (port is all digits and
 * in 1..65535), else 0. Lets callers reject bad --map arguments at parse time. */
int mo_service_map_entry_valid(const char *entry);

/* Port registered for `uri`, or `fallback` when the map is NULL/empty, holds
 * no matching entry, or `uri` is NULL. Later entries win over earlier ones. */
int mo_service_map_resolve(mo_service_map_t map, const char *uri, int fallback);

#ifdef __cplusplus
}
#endif

#endif /* MO_SERVICE_MAP_H_INCLUDED */
