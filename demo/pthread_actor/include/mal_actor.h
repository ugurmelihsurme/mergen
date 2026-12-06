/*
 * mal_actor.h — pthread shim for the vendored malactor (CNES libmalactor).
 *
 * The real malactor runs each MAL actor on a czmq zactor (thread + $TERM
 * pipe) and its headers pull in <czmq.h>. The Cyclone DDS tree has no czmq,
 * so this drop-in replacement exposes the SAME mal_actor_* surface the demo
 * sources use, backed by a plain pthread: termination is a flag instead of a
 * pipe message, and the poll loop waits with a timeout instead of blocking on
 * the pipe. Demo sources (pubsub_app_*, invoke_app_*, app_shutdown) compile
 * unchanged against either header — demo/CMakeLists.txt puts this directory
 * on the include path only when MO_TRANSPORT_ZMQ is OFF.
 *
 * Differences from the vendored malactor (all deliberate, all demo-scale):
 *   - no command pipe: mal_actor_term() sets a flag; the loop notices within
 *     one poll timeout (100 ms).
 *   - mal_actor_new() sets running=true before the thread starts, so
 *     mal_actor_alive() is true immediately (the zactor version only sets it
 *     inside the thread; the demo wait loop must not see a false negative).
 *   - poller_wait timeouts are not fatal (the backend cannot distinguish
 *     waitset timeout from error); a permanently broken backend spins at
 *     100 ms instead of aborting the actor.
 *   - zclock_sleep() (czmq) is provided as a portable macro because the
 *     ported CNES demo sources call it directly.
 *
 * First-party code (not vendored). MIT — mo_dds_app (B-023).
 */
#ifndef __MAL_ACTOR_SHIM_H_INCLUDED__
#define __MAL_ACTOR_SHIM_H_INCLUDED__

#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "mal_library.h" /* mal_ctx_t, mal_uri_t, mal_endpoint_t, mal_routing_t */

typedef struct _mal_actor_t mal_actor_t;

/* Callback function for initializing an actor */
typedef int mal_actor_initialize_fn(void *self, mal_actor_t *mal_actor);

/* Callback function for finalizing an actor */
typedef int mal_actor_finalize_fn(void *self, mal_actor_t *mal_actor);

int mal_actor_active_count(void);

mal_actor_t *mal_actor_new(
    mal_ctx_t *mal_ctx,
    mal_uri_t *uri,
    void *state,
    mal_actor_initialize_fn *initialize,
    mal_actor_finalize_fn *finalize);

void mal_actor_term(mal_actor_t *actor);
void mal_actor_destroy(mal_ctx_t *mal_ctx, mal_actor_t **self_p);

mal_uri_t *mal_actor_get_uri(mal_actor_t *self);
mal_ctx_t *mal_actor_get_mal_ctx(mal_actor_t *self);
mal_endpoint_t *mal_actor_get_mal_endpoint(mal_actor_t *self);
mal_routing_t *mal_actor_get_router(mal_actor_t *self);
void *mal_actor_get_state(mal_actor_t *self);
bool mal_actor_alive(mal_actor_t *self);
void mal_actor_join(mal_actor_t *self);

int mal_actor_send_command(mal_actor_t *to, char *cmd);

/* zclock_sleep() stand-in (czmq). The ported CNES demo sources call
 * zclock_sleep() directly; in a czmq-less tree this macro keeps them
 * compiling unchanged. */
static inline void mo_shim_sleep_ms(long msecs) {
  struct timespec req;
  req.tv_sec = msecs / 1000;
  req.tv_nsec = (msecs % 1000) * 1000000L;
  while (nanosleep(&req, &req) == -1) {
    /* EINTR: restart the full remainder */
  }
}
#define zclock_sleep(msecs) mo_shim_sleep_ms(msecs)

#ifdef __cplusplus
}
#endif

#endif /* __MAL_ACTOR_SHIM_H_INCLUDED__ */