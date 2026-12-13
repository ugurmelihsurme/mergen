/*
 * mo_backend registry (B-012). Backends are compiled in behind the
 * MO_TRANSPORT_* options; this file wires availability to the vtable and
 * provides lifecycle wrappers that also maintain the core stats counters
 * consumed by the reporting layer (B-042).
 *
 * MIT — mo_dds_app
 */
#include <stdlib.h>
#include <string.h>

#include "momaldds/backend_ops.h"

/* Provided by each backend translation unit. */
#ifdef MO_HAVE_ZMQ
extern const mo_backend_ops_t mo_backend_zmq_ops;
#endif
#ifdef MO_HAVE_CYCLONE
extern const mo_backend_ops_t mo_backend_cyclone_ops;
#endif
#ifdef MO_HAVE_FASTDDS
extern const mo_backend_ops_t mo_backend_fastdds_ops;
#endif

#define MO_REGISTRY_MAX 8

static const mo_backend_ops_t *g_ops[MO_REGISTRY_MAX];
static unsigned g_count;
static int g_initialised;

void mo_backend_registry_init(void) {
  if (g_initialised)
    return;
  g_count = 0;
#ifdef MO_HAVE_ZMQ
  g_ops[g_count++] = &mo_backend_zmq_ops;
#endif
#ifdef MO_HAVE_CYCLONE
  g_ops[g_count++] = &mo_backend_cyclone_ops;
#endif
#ifdef MO_HAVE_FASTDDS
  g_ops[g_count++] = &mo_backend_fastdds_ops;
#endif
  g_initialised = 1;
}

static const mo_backend_ops_t *find_ops(const char *name) {
  unsigned i;
  if (!name)
    return NULL;
  mo_backend_registry_init();
  for (i = 0; i < g_count; i++)
    if (strcmp(g_ops[i]->name, name) == 0)
      return g_ops[i];
  return NULL;
}

int mo_backend_available(const char *name) { return find_ops(name) ? 1 : 0; }

mo_backend_t *mo_backend_create(const char *name,
                                const char *hostname, const char *port) {
  return mo_backend_create_ex(name, hostname, port, NULL);
}

mo_backend_t *mo_backend_create_ex(const char *name,
                                   const char *hostname, const char *port,
                                   mo_service_map_t service_map) {
  const mo_backend_ops_t *ops = find_ops(name);
  mo_backend_t *backend;

  if (!ops)
    return NULL;
  backend = (mo_backend_t *)calloc(1, sizeof(mo_backend_t));
  if (!backend)
    return NULL;
  backend->ops = ops;
  backend->stats.healthy = -1;
  if (ops->create(backend, hostname, port, service_map) != 0) {
    free(backend);
    return NULL;
  }
  return backend;
}

int mo_backend_start(mo_backend_t *backend) {
  if (!backend || !backend->ops->start)
    return -1;
  return backend->ops->start(backend);
}

int mo_backend_stop(mo_backend_t *backend) {
  if (!backend || !backend->ops->stop)
    return -1;
  return backend->ops->stop(backend);
}

void mo_backend_destroy(mo_backend_t *backend) {
  if (!backend)
    return;
  if (backend->ops->destroy)
    backend->ops->destroy(backend);
  free(backend);
}

mal_ctx_t *mo_backend_get_mal_ctx(mo_backend_t *backend) {
  if (!backend || !backend->ops->mal_ctx)
    return NULL;
  return backend->ops->mal_ctx(backend);
}

void mo_backend_record_tx(mo_backend_t *backend) {
  if (backend)
    backend->stats.tx_messages++;
}

void mo_backend_record_rx(mo_backend_t *backend) {
  if (backend)
    backend->stats.rx_messages++;
}

void mo_backend_record_error(mo_backend_t *backend, int healthy_after) {
  if (!backend)
    return;
  backend->stats.errors++;
  backend->stats.healthy = healthy_after;
}