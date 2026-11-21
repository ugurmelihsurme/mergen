/*
 * mo_backend_ops — pluggable transport backend vtable (B-012 / REQ-ARCH-01).
 *
 * One vtable implementation exists per transport (zmq now; cyclone/fastdds in
 * Phase 2). All of them expose a wired mal_ctx_t so CNES MAL services
 * (pubsub/invoke/poll/submit) run unchanged on top (see ARCHITECTURE.md).
 *
 * MIT — mo_dds_app
 */
#ifndef MO_BACKEND_OPS_H_INCLUDED
#define MO_BACKEND_OPS_H_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "mal_library.h"  /* mal_ctx_t + mal_uri_t/endpoint/poller/message types */

struct mo_backend;

/* Optional service->port overrides: array of "<endpoint-uri><port>" strings
 * (e.g. "malzmtp://localhost:6666/pubsub_app/broker6700"), NULL-terminated or
 * NULL. Needed on transports whose default URI mapping derives the socket port
 * from the MAL URI port only (e.g. malzmq): without distinct ports per
 * endpoint, cross-process routing loops back into the sender. Phase-2c policy
 * file (mo_dds_router.json) will replace this quick option. */
typedef const char *const *mo_service_map_t;

/* Per-backend counters; maintained by mo_backend_* wrappers so the core
 * reporting layer (B-042, REQ-REP-01) has a single source of truth. */
typedef struct mo_backend_stats {
  uint64_t tx_messages;      /* messages handed to this backend          */
  uint64_t rx_messages;      /* messages received through this backend   */
  uint64_t errors;           /* transport-level errors                   */
  uint64_t fallback_events;  /* times policy moved traffic away (2c)     */
  int      healthy;          /* -1 unknown, 0 unhealthy, 1 healthy       */
} mo_backend_stats_t;

/* Transport vtable. create() must leave the backend usable but not bound;
 * start() binds/opens sockets; destroy() releases everything it created. */
typedef struct mo_backend_ops {
  const char *name;  /* "zmq" | "cyclone" | "fastdds" */

  int (*create)(struct mo_backend *self, const char *hostname, const char *port,
                mo_service_map_t service_map);
  int (*start)(struct mo_backend *self);
  int (*stop)(struct mo_backend *self);
  void (*destroy)(struct mo_backend *self);

  /* MAL binding handle: returned pointer is owned by the backend and stays
   * valid until destroy(). Use with mal_endpoint_new/mal_pubsub_* APIs. */
  mal_ctx_t *(*mal_ctx)(struct mo_backend *self);

  /* Optional; may be NULL. Fills backend-reported health (else counters only). */
  int (*stats)(struct mo_backend *self, mo_backend_stats_t *out);
} mo_backend_ops_t;

typedef struct mo_backend {
  const mo_backend_ops_t *ops;
  void *impl;              /* backend private state */
  mo_backend_stats_t stats; /* maintained by core wrappers */
} mo_backend_t;

/* --- registry (backends compiled into the process) --- */

/* Idempotent; registers the compiled-in backends. */
void mo_backend_registry_init(void);

/* 1 if a backend with this name is compiled in, else 0. */
int mo_backend_available(const char *name);

/* Full lifecycle helpers; NULL/failed create returns NULL. */
mo_backend_t *mo_backend_create(const char *name,
                                const char *hostname, const char *port);
mo_backend_t *mo_backend_create_ex(const char *name,
                                   const char *hostname, const char *port,
                                   mo_service_map_t service_map);
int  mo_backend_start(mo_backend_t *backend);
int  mo_backend_stop(mo_backend_t *backend);
void mo_backend_destroy(mo_backend_t *backend);

/* Convenience: wired mal_ctx (never NULL after successful start path). */
mal_ctx_t *mo_backend_get_mal_ctx(mo_backend_t *backend);

/* Counter hooks used by core code (and later by the policy engine). */
void mo_backend_record_tx(mo_backend_t *backend);
void mo_backend_record_rx(mo_backend_t *backend);
void mo_backend_record_error(mo_backend_t *backend, int healthy_after);

#ifdef __cplusplus
}
#endif

#endif /* MO_BACKEND_OPS_H_INCLUDED */