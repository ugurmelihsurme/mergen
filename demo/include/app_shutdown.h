/*
 * app_shutdown — orderly MAL actor teardown for the demo binaries.
 *
 * mal_actor_join() spins until the actor thread clears its running flag, and
 * that flag is only cleared after the actor receives "$TERM". A role that was
 * never told to stop (e.g. the pubsub broker, a pure service) therefore hangs
 * the process on exit. This helper asks live actors to stop first, so Ctrl-C
 * always ends the process.
 *
 * MIT — mo_dds_app
 */
#ifndef MO_DEMO_APP_SHUTDOWN_H
#define MO_DEMO_APP_SHUTDOWN_H

#include "mal_actor.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Terminates the actor if it is still running, waits for it, destroys it and
 * clears *actor. Safe with NULL / already-destroyed actors. */
void mo_app_destroy_actor(mal_ctx_t *mal_ctx, mal_actor_t **actor);

#ifdef __cplusplus
}
#endif

#endif /* MO_DEMO_APP_SHUTDOWN_H */
