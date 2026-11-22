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
#include "momaldds/mo_log.h"
#include "momaldds/mo_service_map.h"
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

/* ---- service->port URI mapping ------------------------------------------
 * Default malzmq mapping sends all traffic to tcp://<uri-host>:<uri-port>,
 * which loops back into the sender's own ROUTER when several processes share
 * one base port. The URI->port resolution itself lives in mo_service_map
 * (pure logic, unit-tested); this file only bridges it to malzmq's mapping
 * hooks. */

static zmq_impl_t *g_zmq_map_impl = NULL; /* single backend per process */

/* Thin bridge used by the malzmq mapping hooks below: resolve through
 * mo_service_map, and trace the fallback so a missing --map entry (which
 * silently sends the reply back into this process) is visible. */
static int zmq_mapped_port(mo_service_map_t map, const char *uri, int fallback) {
  int port;

  if (!map || !uri)
    return fallback;
  port = mo_service_map_resolve(map, uri, fallback);
  if (port == fallback && mo_log_enabled(MO_LOG_WARNING)) {
    const mo_log_field_t fields[] = {{"uri", uri},
                                     {"port", "(uri default)"},
                                     {"reason", "no map entry"}};
    mo_log_write_fields(MO_LOG_WARNING, "mo.transport.route.unmapped", fields,
                        sizeof(fields) / sizeof(fields[0]),
                        "no service-map entry for %s; using the URI port", uri);
  }
  return port;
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
  /* Ownership: mal_ctx_destroy() runs the binding destructor
   * (malzmq_ctx_destroy), which frees the malzmq context AND the header.
   * Destroying impl->zctx here as well would free them twice. Only when the
   * binding was never installed (malzmq_ctx_new failed) may the pieces be
   * released directly — and then mal_ctx_destroy must not be called either,
   * because it dispatches through a NULL binding hook. */
  if (impl->zctx) {
    impl->zctx = NULL;
    impl->header = NULL;
    mal_ctx_destroy(&impl->mal_ctx);
  } else {
    free(impl->header);
    free(impl->mal_ctx);
  }
  free(impl->hostname);
  free(impl->port);
  free(impl);
  self->impl = NULL;
  return -1;
}

static int zmq_start(mo_backend_t *self) {
  zmq_impl_t *impl = (zmq_impl_t *)self->impl;
  /* The port the sockets are ACTUALLY bound to is not necessarily impl->port:
   * with a service map, map_get_local_ptp() binds MO_ZMQ_BIND_PORT so several
   * processes can share one canonical URI space. Logging impl->port there would
   * tell an operator the node listens on a port it does not own — a record that
   * lies is worse than no record, so both are reported. */
  const char *env_bind = impl->service_map ? getenv("MO_ZMQ_BIND_PORT") : NULL;
  const char *bind_port = (env_bind && *env_bind) ? env_bind : impl->port;
  const mo_log_field_t fields[] = {{"backend", "zmq"},
                                   {"bind_host", impl->hostname},
                                   {"bind_port", bind_port},
                                   {"uri_port", impl->port},
                                   {"service_map", impl->service_map ? "custom" : "default"}};
  int rc;

  if (mo_log_enabled(MO_LOG_NOTICE))
    mo_log_write_fields(MO_LOG_NOTICE, "mo.transport.backend.start", fields,
                        sizeof(fields) / sizeof(fields[0]),
                        "starting malzmq transport on %s:%s", impl->hostname,
                        bind_port);
  rc = malzmq_ctx_start(impl->zctx);
  if (rc != 0 && mo_log_enabled(MO_LOG_ERR)) {
    const mo_log_field_t err[] = {{"backend", "zmq"}, {"rc", "nonzero"}};
    mo_log_write_fields(MO_LOG_ERR, "mo.transport.backend.start_failed", err,
                        sizeof(err) / sizeof(err[0]),
                        "malzmq event loop returned %d", rc);
  }
  return rc;
}

static int zmq_stop(mo_backend_t *self) {
  zmq_impl_t *impl = (zmq_impl_t *)self->impl;

  if (mo_log_enabled(MO_LOG_NOTICE)) {
    const mo_log_field_t fields[] = {{"backend", "zmq"}};
    mo_log_write_fields(MO_LOG_NOTICE, "mo.transport.backend.stop", fields, 1,
                        "stopping malzmq transport");
  }
  return malzmq_ctx_stop(impl->zctx);
}

static void zmq_destroy(mo_backend_t *self) {
  zmq_impl_t *impl = (zmq_impl_t *)self->impl;
  if (!impl)
    return;
  /* mal_ctx_destroy() owns the binding context: it calls malzmq_ctx_destroy,
   * which also frees the header. impl->zctx must not be destroyed here (the
   * mal_ctx copy of the pointer would dangle and be freed twice). */
  impl->zctx = NULL;
  impl->header = NULL;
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