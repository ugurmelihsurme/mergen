/*
 * mo_maldds.h — frozen pure-C facade API of libmomaldds (B-051, REQ-API-01).
 *
 * This is the ONE public surface applications use. It leaks no DDS or MAL
 * type: opaque handle, plain C strings, byte buffers, callbacks, status enum.
 * Everything below the facade (mal_ctx, mal poller, mo_router, backend
 * vtables) is private to maldds/mo_maldds.c.
 *
 * Threading: the facade core is NOT thread-safe; callers serialize (the
 * runtime glue may add locking around the transport, slice B-051/2).
 *
 * MIT — mo_dds_app
 */
#ifndef MO_MALDDS_H_INCLUDED
#define MO_MALDDS_H_INCLUDED

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Status                                                              */
/* ------------------------------------------------------------------ */

typedef enum {
  MO_MALDDS_OK = 0,          /* success */
  MO_MALDDS_ERR_ARG = -1,    /* NULL / empty / inconsistent argument */
  MO_MALDDS_ERR_NOMEM = -2,  /* allocation failed */
  MO_MALDDS_ERR_NOTFOUND = -3, /* unknown channel / service / entry */
  MO_MALDDS_ERR_FULL = -4,   /* subscription or handler table at capacity */
  MO_MALDDS_ERR_EXISTS = -5, /* duplicate channel or service */
  MO_MALDDS_ERR_STATE = -6,  /* operation not valid in current state */
  MO_MALDDS_ERR_UNSUPPORTED = -7 /* backend not compiled in (runtime glue) */
} mo_maldds_status_t;

/* Stable, non-NULL name for every status value (incl. out-of-range:
 * "invalid"). Never NULL. */
const char *mo_maldds_status_name(mo_maldds_status_t status);

/* ------------------------------------------------------------------ */
/* Configuration                                                       */
/* ------------------------------------------------------------------ */

#define MO_MALDDS_DEFAULT_BACKEND "zmq"
#define MO_MALDDS_DEFAULT_MAX_SUBSCRIPTIONS 16
#define MO_MALDDS_DEFAULT_MAX_HANDLERS 16

typedef struct {
  const char *backend; /* "zmq" | "cyclone"; NULL -> MO_MALDDS_DEFAULT_BACKEND.
                          Availability is checked by the runtime glue, not the
                          pure core. Empty string is MO_MALDDS_ERR_ARG. */
  const char *endpoint; /* transport endpoint; NULL -> backend default */
  const char *node_id;  /* this node's identity; NULL -> backend default */
  size_t max_subscriptions; /* 0 -> MO_MALDDS_DEFAULT_MAX_SUBSCRIPTIONS */
  size_t max_handlers;      /* 0 -> MO_MALDDS_DEFAULT_MAX_HANDLERS */
} mo_maldds_config_t;

/* ------------------------------------------------------------------ */
/* Callbacks                                                           */
/* ------------------------------------------------------------------ */

/* Delivery callback. `data` is valid only for the duration of the call. */
typedef void (*mo_maldds_rx_fn)(void *user, const char *channel,
                                const uint8_t *data, size_t size);

/* Invoke (request/response) handler. Write at most `resp_cap` bytes into
 * `resp`, set *resp_size (resp_size may be NULL when nothing is returned).
 * Return MO_MALDDS_OK on success or a negative status on failure. */
typedef mo_maldds_status_t (*mo_maldds_invoke_fn)(
    void *user, const uint8_t *req, size_t req_size, uint8_t *resp,
    size_t resp_cap, size_t *resp_size);

/* ------------------------------------------------------------------ */
/* Handle (opaque)                                                     */
/* ------------------------------------------------------------------ */

typedef struct mo_maldds_s mo_maldds_t;

/* ------------------------------------------------------------------ */
/* Handle lifecycle                                                    */
/* ------------------------------------------------------------------ */

/* Create a facade instance. `config` may be NULL (all defaults). Copies all
 * strings; the caller may free/reuse `config` immediately. NULL handle on
 * failure (allocation, invalid config). */
mo_maldds_t *mo_maldds_init(const mo_maldds_config_t *config);

/* Destroy and free. NULL is a safe no-op. */
void mo_maldds_destroy(mo_maldds_t *handle);

/* ------------------------------------------------------------------ */
/* Publish / subscribe                                                 */
/* ------------------------------------------------------------------ */

/* Publish `data`/`size` on `channel`. Delivers synchronously to the local
 * subscriber of that channel, if any (one callback per channel; transport
 * fan-out to remote readers is the backend's job). No local subscriber is
 * NOT an error. NULL handle / empty channel / (NULL data with size > 0)
 * -> MO_MALDDS_ERR_ARG. */
mo_maldds_status_t mo_maldds_publish(mo_maldds_t *handle, const char *channel,
                                     const uint8_t *data, size_t size);

/* Register `cb` for `channel`. Duplicate channel -> MO_MALDDS_ERR_EXISTS.
 * Table full -> MO_MALDDS_ERR_FULL. */
mo_maldds_status_t mo_maldds_subscribe(mo_maldds_t *handle, const char *channel,
                                       mo_maldds_rx_fn cb, void *user);

/* Remove the local subscriber of `channel`. Unknown channel ->
 * MO_MALDDS_ERR_NOTFOUND. */
mo_maldds_status_t mo_maldds_unsubscribe(mo_maldds_t *handle,
                                         const char *channel);

/* Drain pending transport deliveries into the local callbacks. In the pure
 * core (no transport attached) this is a documented no-op returning
 * MO_MALDDS_OK. `timeout_ms` < 0 waits indefinitely; 0 does not block. */
mo_maldds_status_t mo_maldds_poll(mo_maldds_t *handle, int timeout_ms);

/* ------------------------------------------------------------------ */
/* Invoke / register (request-response services)                       */
/* ------------------------------------------------------------------ */

/* Register `fn` as the handler of `service`. Duplicate service ->
 * MO_MALDDS_ERR_EXISTS. Table full -> MO_MALDDS_ERR_FULL. */
mo_maldds_status_t mo_maldds_register(mo_maldds_t *handle, const char *service,
                                      mo_maldds_invoke_fn fn, void *user);

/* Remove the handler of `service`. Unknown service -> MO_MALDDS_ERR_NOTFOUND. */
mo_maldds_status_t mo_maldds_unregister(mo_maldds_t *handle,
                                        const char *service);

/* Call the handler of `service`. Unknown service -> MO_MALDDS_ERR_NOTFOUND.
 * The handler's status is returned unchanged. Validation: NULL handle,
 * empty service, (NULL req with req_size > 0), (NULL resp with resp_cap > 0)
 * -> MO_MALDDS_ERR_ARG. */
mo_maldds_status_t mo_maldds_invoke(mo_maldds_t *handle, const char *service,
                                    const uint8_t *req, size_t req_size,
                                    uint8_t *resp, size_t resp_cap,
                                    size_t *resp_size);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* MO_MALDDS_H_INCLUDED */