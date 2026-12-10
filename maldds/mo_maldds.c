/*
 * mo_maldds.c — B-051 pure-C facade implementation (slice 1: core logic).
 *
 * Slice-1 scope (this file): config defaults/validation, subscription and
 * handler string tables (duplicate / capacity / remove with slot compaction),
 * synchronous publish -> local-callback dispatch, invoke passthrough,
 * documented poll no-op, stable status names. No backend calls: the facade
 * core never touches mal_ctx / poller / mo_router / mo_backend_* (registry
 * lives in mo_dds); runtime glue is slice 2 (B-061).
 *
 * Thread-safety: none in the core (see mo_maldds.h). Callers serialize.
 */
#include "momaldds/mo_maldds.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Internal tables                                                      */
/* ------------------------------------------------------------------ */

typedef struct {
  char *channel;
  mo_maldds_rx_fn cb;
  void *user;
} mo_maldds_sub_t;

typedef struct {
  char *service;
  mo_maldds_invoke_fn fn;
  void *user;
} mo_maldds_handler_t;

struct mo_maldds_s {
  char *backend; /* owned copy; never NULL after successful init */
  char *endpoint; /* owned copy or NULL */
  char *node_id;  /* owned copy or NULL */

  mo_maldds_sub_t *subs;
  size_t sub_count;
  size_t sub_cap;

  mo_maldds_handler_t *handlers;
  size_t handler_count;
  size_t handler_cap;
};

/* ------------------------------------------------------------------ */
/* Small helpers                                                        */
/* ------------------------------------------------------------------ */

static char *dup_or_null(const char *s) {
  if (s == NULL) {
    return NULL;
  }
  size_t n = strlen(s) + 1;
  char *copy = (char *)malloc(n);
  if (copy != NULL) {
    memcpy(copy, s, n);
  }
  return copy;
}

static int valid_str(const char *s) { return s != NULL && s[0] != '\0'; }

static size_t sub_find(mo_maldds_t *h, const char *channel) {
  for (size_t i = 0; i < h->sub_count; ++i) {
    if (strcmp(h->subs[i].channel, channel) == 0) {
      return i;
    }
  }
  return (size_t)-1;
}

static size_t handler_find(mo_maldds_t *h, const char *service) {
  for (size_t i = 0; i < h->handler_count; ++i) {
    if (strcmp(h->handlers[i].service, service) == 0) {
      return i;
    }
  }
  return (size_t)-1;
}

/* Remove entry `idx`, compacting the table so freed slots stay reusable. */
static void sub_remove_at(mo_maldds_t *h, size_t idx) {
  free(h->subs[idx].channel);
  for (size_t i = idx; i + 1 < h->sub_count; ++i) {
    h->subs[i] = h->subs[i + 1];
  }
  --h->sub_count;
}

static void handler_remove_at(mo_maldds_t *h, size_t idx) {
  free(h->handlers[idx].service);
  for (size_t i = idx; i + 1 < h->handler_count; ++i) {
    h->handlers[i] = h->handlers[i + 1];
  }
  --h->handler_count;
}

/* ------------------------------------------------------------------ */
/* Status names                                                         */
/* ------------------------------------------------------------------ */

const char *mo_maldds_status_name(mo_maldds_status_t status) {
  switch (status) {
  case MO_MALDDS_OK:
    return "ok";
  case MO_MALDDS_ERR_ARG:
    return "err_arg";
  case MO_MALDDS_ERR_NOMEM:
    return "err_nomem";
  case MO_MALDDS_ERR_NOTFOUND:
    return "err_notfound";
  case MO_MALDDS_ERR_FULL:
    return "err_full";
  case MO_MALDDS_ERR_EXISTS:
    return "err_exists";
  case MO_MALDDS_ERR_STATE:
    return "err_state";
  case MO_MALDDS_ERR_UNSUPPORTED:
    return "err_unsupported";
  default:
    return "invalid";
  }
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                            */
/* ------------------------------------------------------------------ */

mo_maldds_t *mo_maldds_init(const mo_maldds_config_t *config) {
  const char *backend = MO_MALDDS_DEFAULT_BACKEND;
  const char *endpoint = NULL;
  const char *node_id = NULL;
  size_t max_subs = MO_MALDDS_DEFAULT_MAX_SUBSCRIPTIONS;
  size_t max_handlers = MO_MALDDS_DEFAULT_MAX_HANDLERS;

  if (config != NULL) {
    if (config->backend != NULL) {
      if (config->backend[0] == '\0') {
        return NULL; /* empty backend string is invalid */
      }
      backend = config->backend;
    }
    endpoint = config->endpoint;
    node_id = config->node_id;
    if (config->max_subscriptions > 0) {
      max_subs = config->max_subscriptions;
    }
    if (config->max_handlers > 0) {
      max_handlers = config->max_handlers;
    }
  }

  mo_maldds_t *h = (mo_maldds_t *)calloc(1, sizeof(*h));
  if (h == NULL) {
    return NULL;
  }
  h->backend = dup_or_null(backend);
  h->endpoint = dup_or_null(endpoint);
  h->node_id = dup_or_null(node_id);
  h->subs = (mo_maldds_sub_t *)calloc(max_subs, sizeof(*h->subs));
  h->handlers =
      (mo_maldds_handler_t *)calloc(max_handlers, sizeof(*h->handlers));
  if (h->backend == NULL || h->subs == NULL || h->handlers == NULL) {
    free(h->backend);
    free(h->endpoint);
    free(h->node_id);
    free(h->subs);
    free(h->handlers);
    free(h);
    return NULL;
  }
  h->sub_cap = max_subs;
  h->handler_cap = max_handlers;
  return h;
}

void mo_maldds_destroy(mo_maldds_t *handle) {
  if (handle == NULL) {
    return;
  }
  for (size_t i = 0; i < handle->sub_count; ++i) {
    free(handle->subs[i].channel);
  }
  for (size_t i = 0; i < handle->handler_count; ++i) {
    free(handle->handlers[i].service);
  }
  free(handle->subs);
  free(handle->handlers);
  free(handle->backend);
  free(handle->endpoint);
  free(handle->node_id);
  free(handle);
}

/* ------------------------------------------------------------------ */
/* Publish / subscribe                                                  */
/* ------------------------------------------------------------------ */

static const uint8_t k_empty_payload[1] = {0};

mo_maldds_status_t mo_maldds_publish(mo_maldds_t *handle, const char *channel,
                                     const uint8_t *data, size_t size) {
  if (handle == NULL || !valid_str(channel)) {
    return MO_MALDDS_ERR_ARG;
  }
  if (data == NULL && size > 0) {
    return MO_MALDDS_ERR_ARG;
  }
  const size_t idx = sub_find(handle, channel);
  if (idx != (size_t)-1) {
    const uint8_t *payload = (size > 0) ? data : k_empty_payload;
    handle->subs[idx].cb(handle->subs[idx].user, channel, payload, size);
  }
  /* No local subscriber is NOT an error (transport fan-out is slice 2). */
  return MO_MALDDS_OK;
}

mo_maldds_status_t mo_maldds_subscribe(mo_maldds_t *handle,
                                       const char *channel,
                                       mo_maldds_rx_fn cb, void *user) {
  if (handle == NULL || !valid_str(channel) || cb == NULL) {
    return MO_MALDDS_ERR_ARG;
  }
  if (sub_find(handle, channel) != (size_t)-1) {
    return MO_MALDDS_ERR_EXISTS;
  }
  if (handle->sub_count >= handle->sub_cap) {
    return MO_MALDDS_ERR_FULL;
  }
  char *copy = dup_or_null(channel);
  if (copy == NULL) {
    return MO_MALDDS_ERR_NOMEM;
  }
  mo_maldds_sub_t *slot = &handle->subs[handle->sub_count];
  slot->channel = copy;
  slot->cb = cb;
  slot->user = user;
  ++handle->sub_count;
  return MO_MALDDS_OK;
}

mo_maldds_status_t mo_maldds_unsubscribe(mo_maldds_t *handle,
                                         const char *channel) {
  if (handle == NULL || !valid_str(channel)) {
    return MO_MALDDS_ERR_ARG;
  }
  const size_t idx = sub_find(handle, channel);
  if (idx == (size_t)-1) {
    return MO_MALDDS_ERR_NOTFOUND;
  }
  sub_remove_at(handle, idx);
  return MO_MALDDS_OK;
}

mo_maldds_status_t mo_maldds_poll(mo_maldds_t *handle, int timeout_ms) {
  (void)timeout_ms;
  if (handle == NULL) {
    return MO_MALDDS_ERR_ARG;
  }
  /* Pure core, no transport attached: documented no-op. Slice-2 glue wires
   * the poller here. */
  return MO_MALDDS_OK;
}

/* ------------------------------------------------------------------ */
/* Invoke / register                                                    */
/* ------------------------------------------------------------------ */

mo_maldds_status_t mo_maldds_register(mo_maldds_t *handle,
                                      const char *service,
                                      mo_maldds_invoke_fn fn, void *user) {
  if (handle == NULL || !valid_str(service) || fn == NULL) {
    return MO_MALDDS_ERR_ARG;
  }
  if (handler_find(handle, service) != (size_t)-1) {
    return MO_MALDDS_ERR_EXISTS;
  }
  if (handle->handler_count >= handle->handler_cap) {
    return MO_MALDDS_ERR_FULL;
  }
  char *copy = dup_or_null(service);
  if (copy == NULL) {
    return MO_MALDDS_ERR_NOMEM;
  }
  mo_maldds_handler_t *slot = &handle->handlers[handle->handler_count];
  slot->service = copy;
  slot->fn = fn;
  slot->user = user;
  ++handle->handler_count;
  return MO_MALDDS_OK;
}

mo_maldds_status_t mo_maldds_unregister(mo_maldds_t *handle,
                                        const char *service) {
  if (handle == NULL || !valid_str(service)) {
    return MO_MALDDS_ERR_ARG;
  }
  const size_t idx = handler_find(handle, service);
  if (idx == (size_t)-1) {
    return MO_MALDDS_ERR_NOTFOUND;
  }
  handler_remove_at(handle, idx);
  return MO_MALDDS_OK;
}

mo_maldds_status_t mo_maldds_invoke(mo_maldds_t *handle, const char *service,
                                    const uint8_t *req, size_t req_size,
                                    uint8_t *resp, size_t resp_cap,
                                    size_t *resp_size) {
  if (handle == NULL || !valid_str(service)) {
    return MO_MALDDS_ERR_ARG;
  }
  if (req == NULL && req_size > 0) {
    return MO_MALDDS_ERR_ARG;
  }
  if (resp == NULL && resp_cap > 0) {
    return MO_MALDDS_ERR_ARG;
  }
  const size_t idx = handler_find(handle, service);
  if (idx == (size_t)-1) {
    return MO_MALDDS_ERR_NOTFOUND;
  }
  /* Handler's status is returned unchanged. */
  return handle->handlers[idx].fn(handle->handlers[idx].user, req, req_size,
                                  resp, resp_cap, resp_size);
}