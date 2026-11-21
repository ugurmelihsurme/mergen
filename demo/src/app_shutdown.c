/*
 * app_shutdown — see include/app_shutdown.h
 * MIT — mo_dds_app
 */
#include <stddef.h>

#include "app_shutdown.h"

void mo_app_destroy_actor(mal_ctx_t *mal_ctx, mal_actor_t **actor) {
  if (!actor || !*actor)
    return;
  if (mal_actor_alive(*actor))
    mal_actor_term(*actor);
  mal_actor_join(*actor);
  mal_actor_destroy(mal_ctx, actor);
}
