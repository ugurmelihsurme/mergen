/*
 * mo_invoke_demo — B-014 / REQ-FUNC-02: CNES invoke (request/response)
 * interaction with provider and consumer as separate processes, transport
 * selected at launch through the mo_backend_ops vtable.
 *
 *   MO_ZMQ_BIND_PORT=6800 mo_invoke_demo --role provider --port 6666 \
 *       --map=malzmtp://localhost:6666/invoke_app/myprovider=6800 \
 *       --map=malzmtp://localhost:6666/invoke_app/myconsumer=6802
 *
 * Both map entries are required: the consumer sends to myprovider, and the
 * provider answers to the myconsumer URI (a missing entry sends the reply to
 * the canonical port, i.e. back into the sender's own ROUTER).
 *
 * The consumer sends one testarea/testinvoke request at startup (CNES app
 * behaviour), prints the provider response and exits. The provider stays up
 * as a service; Ctrl-C stops either side.
 *
 * Cyclone DDS tree (B-023): no --map (DDS discovers peers); MO_DDS_DOMAIN
 * picks the DDS domain (both processes must agree), e.g.
 *   MO_DDS_DOMAIN=42 mo_invoke_demo --role provider --backend cyclone
 * The Fast DDS tree (B-031) runs the same scenario with --backend fastdds.
 *
 * MIT — mo_dds_app
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "momaldds/backend_ops.h"
#include "app_log.h"
#include "app_router.h"
#include "app_shutdown.h"
#include "map_args.h"
#include "malbinary_encoder.h"
#include "malbinary_decoder.h"
#include "invoke_app.h"
#include "invoke_app_myprovider.h"
#include "invoke_app_myconsumer.h"

static mo_backend_t *g_backend;
static volatile sig_atomic_t g_stop = 0;
mal_actor_t *provider_actor = NULL;
mal_actor_t *consumer_actor = NULL;

static void on_signal(int sig) {
  (void)sig;
  printf("\nmo_invoke_demo: stopping...\n");
  g_stop = 1;
  if (g_backend)
    mo_backend_stop(g_backend); /* zmq: unblocks mo_backend_start (zloop) */
}

static void usage(const char *argv0) {
  fprintf(stderr,
          "usage: %s --role provider|consumer [options]\n"
          "  --backend NAME       transport: zmq | cyclone | fastdds (default:\n"
          "                       first available)\n"
          "  --host HOST          transport host (default: localhost; zmq)\n"
          "  --port PORT          zmq: canonical URI base port; cyclone/fastdds:\n"
          "                       DDS domain fallback (default: 6666)\n"
          "  --map URI=PORT       zmq: route messages for endpoint URI to PORT\n"
          "                       (one entry per service, including this\n"
          "                       process's). cyclone/fastdds: not needed —\n"
          "                       DDS discovers peers by itself.\n"
          "  cyclone/fastdds: MO_DDS_DOMAIN env overrides the DDS domain, e.g.\n"
          "  MO_DDS_DOMAIN=42 (both processes of one scenario must agree).\n",
          argv0);
}

static mo_map_args_t g_map_args;

static int add_map_entry(const char *arg) {
  return mo_map_args_add(&g_map_args, arg);
}
/* --- app wiring (ported from ccsdsmo_malc_plusdds/test/invoke_app/src/invoke_app.c) --- */

int invoke_app_create_provider(bool verbose, mal_ctx_t *mal_ctx,
                               mal_uri_t *provider_uri,
                               mal_encoder_t *encoder, mal_decoder_t *decoder) {
  (void)verbose;
  invoke_app_myprovider_t *provider =
      invoke_app_myprovider_new(encoder, decoder);
  provider_actor = mal_actor_new(mal_ctx, provider_uri, provider,
      invoke_app_myprovider_initialize, invoke_app_myprovider_finalize);
  printf(" * mo_invoke_demo: provider actor: %s\n",
         mal_actor_get_uri(provider_actor));
  return provider_actor ? 0 : -1;
}

int invoke_app_create_consumer(bool verbose, mal_ctx_t *mal_ctx,
                               mal_uri_t *provider_uri,
                               mal_encoder_t *encoder, mal_decoder_t *decoder) {
  (void)verbose;
  mal_blob_t *authentication_id = mal_blob_new(0);
  mal_qoslevel_t qoslevel = MAL_QOSLEVEL_ASSURED;
  mal_uinteger_t priority = 4;
  mal_identifier_list_t *domain = mal_identifier_list_new(0);
  mal_identifier_t *network_zone = mal_identifier_new("Network Zone");
  mal_sessiontype_t session = MAL_SESSIONTYPE_LIVE;
  mal_identifier_t *session_name = mal_identifier_new("LIVE");

  invoke_app_myconsumer_t *consumer = invoke_app_myconsumer_new(provider_uri,
      authentication_id, qoslevel, priority, domain, network_zone, session,
      session_name, encoder, decoder);
  mal_uri_t *consumer_uri = mal_ctx_create_uri(mal_ctx, "invoke_app/myconsumer");
  consumer_actor = mal_actor_new(mal_ctx, consumer_uri, consumer,
      invoke_app_myconsumer_initialize, invoke_app_myconsumer_finalize);
  printf(" * mo_invoke_demo: consumer actor: %s\n",
         mal_actor_get_uri(consumer_actor));
  return consumer_actor ? 0 : -1;
}

void invoke_app_stop_transport(void) {
  g_stop = 1;
  if (g_backend)
    mo_backend_stop(g_backend); /* zmq: unblocks mo_backend_start (zloop) */
}

/* Any actor of this role still running? NULL-guarded: the provider process
 * has no consumer_actor and vice versa. Used by the post-start wait loop. */
static bool any_actor_alive(void) {
  return (provider_actor && mal_actor_alive(provider_actor)) ||
         (consumer_actor && mal_actor_alive(consumer_actor));
}

/* === MAIN === */

int main(int argc, char **argv) {
  const char *role = NULL;
  const char *backend_name = NULL;
  const char *host = "localhost";
  const char *port = "6666";
  const char *default_backend;
  mal_ctx_t *mal_ctx;
  mal_uri_t *provider_uri;
  mal_encoder_t *encoder;
  mal_decoder_t *decoder;
  int i;

  /* CLI demos: line-buffer even when stdout is a pipe, so logs stream. */
  setvbuf(stdout, NULL, _IOLBF, 0);

  for (i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--role") == 0 && i + 1 < argc)
      role = argv[++i];
    else if (strcmp(argv[i], "--backend") == 0 && i + 1 < argc)
      backend_name = argv[++i];
    else if (strcmp(argv[i], "--host") == 0 && i + 1 < argc)
      host = argv[++i];
    else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)
      port = argv[++i];
    else if (strncmp(argv[i], "--map", 5) == 0 && argv[i][5] == '=') {
      if (add_map_entry(argv[i] + 6) != 0) {
        fprintf(stderr, "mo_invoke_demo: bad --map '%s' (want URI=PORT)\n",
                argv[i]);
        return 1;
      }
    } else if (strcmp(argv[i], "--map") == 0 && i + 1 < argc) {
      if (add_map_entry(argv[++i]) != 0) {
        fprintf(stderr, "mo_invoke_demo: bad --map '%s' (want URI=PORT)\n",
                argv[i]);
        return 1;
      }
    } else {
      usage(argv[0]);
      return 1;
    }
  }
  if (!role || (strcmp(role, "provider") && strcmp(role, "consumer"))) {
    usage(argv[0]);
    return 1;
  }

  mo_app_log_start("mo_invoke_demo", role);

  mo_backend_registry_init();
  default_backend = mo_backend_available("zmq") ? "zmq"
                   : mo_backend_available("cyclone") ? "cyclone"
                   : mo_backend_available("fastdds") ? "fastdds"
                   : NULL;
  if (!backend_name)
    backend_name = default_backend;
  if (!backend_name || !mo_backend_available(backend_name)) {
    fprintf(stderr, "mo_invoke_demo: backend '%s' not compiled in\n",
            backend_name ? backend_name : "(none)");
    return 1;
  }

  g_backend = mo_backend_create_ex(backend_name, host, port,
                                   mo_map_args_vector(&g_map_args));
  if (!g_backend) {
    fprintf(stderr, "mo_invoke_demo: cannot create %s backend on %s:%s\n",
            backend_name, host, port);
    return 1;
  }

  /* B-042: start the reporting router before any actor thread exists — the
   * app files note every send/recv through it (see demo/src/app_router.c). */
  mo_app_router_start(backend_name, g_backend);

  mal_ctx = mo_backend_get_mal_ctx(g_backend);
  provider_uri = mal_ctx_create_uri(mal_ctx, "invoke_app/myprovider");
  printf("mo_invoke_demo: role=%s backend=%s provider=%s\n", role, backend_name,
         provider_uri);

  encoder = malbinary_encoder_new(false);
  decoder = malbinary_decoder_new(false);

  if (strcmp(role, "provider") == 0)
    invoke_app_create_provider(true, mal_ctx, provider_uri, encoder, decoder);
  else
    invoke_app_create_consumer(true, mal_ctx, provider_uri, encoder, decoder);

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);

  /* zmq: blocks in the transport event loop until mo_backend_stop().
   * cyclone: DDS is middleware-driven, start() returns immediately — wait
   * here instead. Uniform exit rule for both backends (B-023): stop was
   * requested (signal or the app finished its scenario), or the actor of this
   * role is still running. */
  if (mo_backend_start(g_backend) != 0) {
    fprintf(stderr, "mo_invoke_demo: backend start failed\n");
    mo_backend_destroy(g_backend);
    return 1;
  }
  while (!g_stop && any_actor_alive())
    mo_app_sleep_ms(50);

  printf("mo_invoke_demo: stopped. stats: tx=%llu rx=%llu errors=%llu\n",
         (unsigned long long)g_backend->stats.tx_messages,
         (unsigned long long)g_backend->stats.rx_messages,
         (unsigned long long)g_backend->stats.errors);
  /* B-042: the final partial stats window must reach the log sinks while
   * they are still open — flush before mo_app_log_stop() closes them. */
  mo_app_router_stop();
  mo_app_log_stop("mo_invoke_demo", role, &g_backend->stats);

  mo_app_destroy_actor(mal_ctx, &consumer_actor);
  mo_app_destroy_actor(mal_ctx, &provider_actor);

  mo_backend_destroy(g_backend);
  g_backend = NULL;
  /* B-042: every actor thread is joined now — safe to release the router. */
  mo_app_router_shutdown();
  return 0;
}
