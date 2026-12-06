/*
 * mo_actor_pthread.c — pthread implementation of the mal_actor shim API
 * (see include/mal_actor.h). Mirrors the vendored malactor's run loop
 * (ccsdsmo_malc_plusdds/malactor/src/mal_actor.c): poller wait → recv on the
 * actor endpoint → mal_routing_handle → destroy undelivered messages; the
 * $TERM pipe is replaced by a terminate flag and the blocking wait (-1) by a
 * 100 ms timeout so the flag is noticed promptly.
 *
 * First-party code (not vendored). MIT — mo_dds_app (B-023).
 */
#include "mal_actor.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define SHIM_POLL_TIMEOUT_MS 100

static int active_count = 0;

int mal_actor_active_count(void) {
  return active_count;
}

struct _mal_actor_t {
  mal_poller_t *poller;
  mal_endpoint_t *endpoint;
  mal_routing_t *router;

  mal_actor_initialize_fn *initialize;
  mal_actor_finalize_fn *finalize;

  volatile bool running;
  volatile bool terminated; /* Did caller ask us to quit? */
  pthread_t thread;
};

static void *shim_actor_run(void *arg) {
  mal_actor_t *self = (mal_actor_t *) arg;
  mal_endpoint_t *which;
  int rc;

  if (self->initialize)
    self->initialize(mal_routing_get_state(self->router), self);

  while (!self->terminated) {
    which = NULL;
    rc = mal_poller_wait(self->poller, &which, SHIM_POLL_TIMEOUT_MS);
    if (rc != 0) {
      /* The cyclone binding returns -1 for both waitset timeout and error;
       * re-check the terminate flag either way. A permanently broken backend
       * spins at 100 ms instead of killing the actor (documented difference
       * from the vendored malactor, which treats this as fatal). */
      continue;
    }
    if (!which)
      continue;

    {
      mal_message_t *mal_message = NULL;
      rc = mal_endpoint_recv_message(self->endpoint, &mal_message);
      if ((rc == 0) && mal_message) {
        int ret = mal_routing_handle(self->router, mal_message);
        if ((ret != MAL_ROUTING_NO_HANDLER) &&
            (ret != MAL_ROUTING_BAD_IP_STAGE) &&
            (ret != MAL_ROUTING_UNKNOW_INTERACTION_TYPE)) {
          /* delivered — the handler (or the routing layer) owns the message */
        } else {
          mal_message_destroy(&mal_message,
                              mal_endpoint_get_mal_ctx(self->endpoint));
        }
      }
    }
  }

  if (self->finalize)
    self->finalize(mal_routing_get_state(self->router), self);

  self->running = false;
  active_count -= 1;
  return NULL;
}

mal_actor_t *mal_actor_new(
    mal_ctx_t *mal_ctx,
    mal_uri_t *uri,
    void *state,
    mal_actor_initialize_fn *initialize,
    mal_actor_finalize_fn *finalize) {
  mal_actor_t *self = (mal_actor_t *) malloc(sizeof(mal_actor_t));
  if (!self)
    return NULL;

  self->poller = mal_poller_new(mal_ctx);
  self->endpoint = mal_endpoint_new(mal_ctx, uri);
  mal_poller_add_endpoint(self->poller, self->endpoint);
  self->router = mal_routing_new(self->endpoint, state);
  self->initialize = initialize;
  self->finalize = finalize;
  self->running = false;
  self->terminated = false;

  /* running=true BEFORE the thread starts (the zactor version sets it inside
   * the thread): the demo wait loop polls mal_actor_alive() right after
   * mal_actor_new() returns, and a false negative would exit the process
   * before the scenario ran. */
  self->running = true;
  active_count += 1;
  if (pthread_create(&self->thread, NULL, shim_actor_run, self) != 0) {
    self->running = false;
    active_count -= 1;
    mal_poller_destroy(&self->poller);
    mal_endpoint_destroy(&self->endpoint);
    mal_routing_destroy(&self->router);
    free(self);
    return NULL;
  }
  pthread_detach(self->thread);
  return self;
}

void mal_actor_term(mal_actor_t *actor) {
  if (actor)
    actor->terminated = true;
}

void mal_actor_destroy(mal_ctx_t *mal_ctx, mal_actor_t **self_p) {
  (void) mal_ctx;
  if (self_p && *self_p) {
    mal_actor_t *self = *self_p;
    if (self->running) {
      /* Destroyed without term/join: stop the thread first, then release the
       * poller/endpoint/router it is still using. */
      mal_actor_term(self);
      mal_actor_join(self);
    }
    mal_poller_destroy(&self->poller);
    mal_endpoint_destroy(&self->endpoint);
    mal_routing_destroy(&self->router);
    free(self);
    *self_p = NULL;
  }
}

void *mal_actor_get_state(mal_actor_t *self) {
  return mal_routing_get_state(self->router);
}

mal_ctx_t *mal_actor_get_mal_ctx(mal_actor_t *self) {
  return mal_endpoint_get_mal_ctx(self->endpoint);
}

mal_endpoint_t *mal_actor_get_mal_endpoint(mal_actor_t *self) {
  return self->endpoint;
}

mal_routing_t *mal_actor_get_router(mal_actor_t *self) {
  return self->router;
}

mal_uri_t *mal_actor_get_uri(mal_actor_t *self) {
  return mal_endpoint_get_uri(self->endpoint);
}

bool mal_actor_alive(mal_actor_t *self) {
  return self->running;
}

void mal_actor_join(mal_actor_t *self) {
  while (self->running) {
    zclock_sleep(100);
  }
}

int mal_actor_send_command(mal_actor_t *to, char *cmd) {
  /* No command pipe in the shim: "$TERM" maps to the terminate flag, anything
   * else is ignored (the demo never sends other commands; the vendored actor
   * asserts on unknown ones). */
  if (to && cmd && strcmp(cmd, "$TERM") == 0)
    to->terminated = true;
  return 0;
}