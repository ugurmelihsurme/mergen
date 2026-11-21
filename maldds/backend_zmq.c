/*
 * mo_backend_zmq — wraps CNES malzmq (ZeroMQ transport) in the mo_backend_ops
 * vtable (B-012 / REQ-DEP-01). Built only when MO_TRANSPORT_ZMQ=ON.
 *
 * MIT — mo_dds_app
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "momaldds/backend_ops.h"
#include "malzmq.h"

typedef struct {
  mal_ctx_t *mal_ctx;
  malzmq_header_t *header;
  malzmq_ctx_t *zctx;
  char *hostname; /* owned; malzmq_ctx_new keeps raw pointers */
  char *port;     /* owned */
  malzmq_mapping_uri_t mapping;
  mo_service_map_t service_map; /* not owned */
} zmq_impl_t;

/* ---- service->port URI mapping (see mo_service_map_t in backend_ops.h) ----
 * Default malzmq mapping sends all traffic to tcp://<uri-host>:<uri-port>,
 * which loops back into the sender's own ROUTER when several processes share
 * one base port. Map entries are "<endpoint-uri><port>" (full target URIs),
 * e.g. "malzmtp://localhost/pubsub_app/broker6700" -> traffic to the broker
 * goes to tcp://localhost:6700. */

static zmq_impl_t *g_zmq_map_impl = NULL; /* single backend per process */

/* Path part of a MAL URI: "malzmtp://host:port/app/service" -> "app/service"
 * (trailing '/' ignored). Map lookups compare paths so an entry keeps working
 * when the canonical port in the URI differs from the socket port.
 * `n` bounds the input: map entries carry the port right after the URI. */
static const char *zmq_uri_path_n(const char *uri, size_t n, size_t *len) {
  const char *end = uri + n;
  const char *scheme = NULL;
  const char *p;
  const char *path = uri;

  for (p = uri; p + 2 < end; p++)
    if (p[0] == ':' && p[1] == '/' && p[2] == '/') {
      scheme = p;
      break;
    }
  if (scheme) {
    path = scheme + 3;
    for (p = path; p < end; p++)
      if (*p == '/') {
        path = p + 1;
        break;
      }
    if (p == end)
      path = scheme + 3; /* no path part at all */
  }
  n = (size_t)(end - path);
  while (n > 0 && path[n - 1] == '/')
    n--;
  *len = n;
  return path;
}

static int zmq_path_equal(const char *a, size_t alen, const char *b, size_t blen) {
  return alen == blen && alen > 0 && strncmp(a, b, alen) == 0;
}

static int zmq_mapped_port(mo_service_map_t map, const char *uri, int fallback) {
  size_t uri_len;
  const char *uri_path;
  int i;

  if (!map || !uri)
    return fallback;
  uri_path = zmq_uri_path_n(uri, strlen(uri), &uri_len);
  for (i = 0; map[i]; i++) {
    const char *entry = map[i];
    size_t elen = strlen(entry);
    size_t digits = 0;
    size_t entry_uri_len;
    const char *entry_path;
    int p;

    while (digits < elen && isdigit((unsigned char)entry[elen - 1 - digits]))
      digits++;
    if (digits == 0 || digits == elen)
      continue;
    entry_path = zmq_uri_path_n(entry, elen - digits, &entry_uri_len);
    if (!zmq_path_equal(entry_path, entry_uri_len, uri_path, uri_len))
      continue;
    p = atoi(entry + (elen - digits));
    if (p > 0)
      return p;
  }
  if (getenv("MO_DDS_ZMQ_MAP_DEBUG"))
    fprintf(stderr, "mo_backend_zmq: no map entry for '%s' (path matched, %s)\n",
            uri, "falling back to the URI port");
  return fallback;
}

static mal_uri_t *map_get_local_ptp(mal_uri_t *maluri) {
  /* Bind port for this process: MO_ZMQ_BIND_PORT overrides the URI base port,
   * so several processes can share one canonical URI space (map keys) while
   * each owns a distinct socket port. */
  const char *env = getenv("MO_ZMQ_BIND_PORT");
  int port = env ? atoi(env) : malzmq_get_port_from_uri(maluri);
  char *out;
  if (port <= 0)
    return NULL;
  out = (char *)malloc(PTP_PROTOCOL_LENGTH + 6 + 8);
  sprintf(out, "%s://*:%d", PTP_PROTOCOL, port);
  return out;
}
static mal_uri_t *map_get_local_mcast(mal_uri_t *maluri) {
  (void)maluri;
  return NULL; /* multicast channel disabled for the demo */
}
static mal_uri_t *map_get_remote_ptp(mal_uri_t *uri_to) {
  zmq_impl_t *impl = g_zmq_map_impl;
  char *host = malzmq_get_host_from_uri(uri_to);
  int port = malzmq_get_port_from_uri(uri_to);
  if (impl && impl->service_map)
    port = zmq_mapped_port(impl->service_map, uri_to, port);
  {
    char *out = (char *)malloc(strlen(host) + 16);
    sprintf(out, "%s://%s:%d", PTP_PROTOCOL, host, port);
    free(host);
    return out;
  }
}
static mal_uri_t *map_get_remote_mcast(mal_uri_t *uri_to) {
  (void)uri_to;
  return NULL; /* everything point-to-point */
}

static int zmq_create(mo_backend_t *self, const char *hostname, const char *port,
                      mo_service_map_t service_map) {
  zmq_impl_t *impl;

  if (!hostname || !port)
    return -1;
  impl = (zmq_impl_t *)calloc(1, sizeof(zmq_impl_t));
  if (!impl)
    return -1;
  impl->hostname = strdup(hostname);
  impl->port = strdup(port);
  if (!impl->hostname || !impl->port)
    goto fail;

  impl->mal_ctx = mal_ctx_new();
  if (!impl->mal_ctx)
    goto fail;
  /* auto-assign session/subscriber/... identities; no mapping file */
  impl->header = malzmq_header_new(NULL, true, 0, true, NULL, NULL, NULL, NULL);
  if (!impl->header)
    goto fail;
  impl->service_map = service_map;
  impl->mapping.get_local_ptp_zmtp_uri = service_map ? map_get_local_ptp : NULL;
  impl->mapping.get_local_mcast_zmtp_uri =
      service_map ? map_get_local_mcast : NULL;
  impl->mapping.get_remote_ptp_zmtp_uri =
      service_map ? map_get_remote_ptp : NULL;
  impl->mapping.get_remote_mcast_zmtp_uri =
      service_map ? map_get_remote_mcast : NULL;
  if (service_map)
    g_zmq_map_impl = impl;
  impl->zctx = malzmq_ctx_new(impl->mal_ctx, service_map ? &impl->mapping : NULL,
                              impl->hostname, impl->port, impl->header, false);
  if (!impl->zctx)
    goto fail;

  self->impl = impl;
  return 0;

fail:
  if (impl->zctx)
    malzmq_ctx_destroy((void **)&impl->zctx); /* also frees header */
  else if (impl->header)
    free(impl->header);
  if (impl->mal_ctx)
    mal_ctx_destroy(&impl->mal_ctx);
  free(impl->hostname);
  free(impl->port);
  free(impl);
  self->impl = NULL;
  return -1;
}

static int zmq_start(mo_backend_t *self) {
  zmq_impl_t *impl = (zmq_impl_t *)self->impl;
  return malzmq_ctx_start(impl->zctx);
}

static int zmq_stop(mo_backend_t *self) {
  zmq_impl_t *impl = (zmq_impl_t *)self->impl;
  return malzmq_ctx_stop(impl->zctx);
}

static void zmq_destroy(mo_backend_t *self) {
  zmq_impl_t *impl = (zmq_impl_t *)self->impl;
  if (!impl)
    return;
  /* malzmq_ctx_destroy frees the header internally (no public header dtor). */
  if (impl->zctx)
    malzmq_ctx_destroy((void **)&impl->zctx);
  else if (impl->header)
    free(impl->header);
  if (impl->mal_ctx)
    mal_ctx_destroy(&impl->mal_ctx);
  if (g_zmq_map_impl == impl)
    g_zmq_map_impl = NULL;
  free(impl->hostname);
  free(impl->port);
  free(impl);
  self->impl = NULL;
}

static mal_ctx_t *zmq_mal_ctx(mo_backend_t *self) {
  return ((zmq_impl_t *)self->impl)->mal_ctx;
}

const mo_backend_ops_t mo_backend_zmq_ops = {
    "zmq", zmq_create, zmq_start, zmq_stop, zmq_destroy, zmq_mal_ctx, NULL};