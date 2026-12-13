/*
 * mo_pubsub_demo — B-013 / REQ-FUNC-01: CNES pubsub interaction
 * (broker + publisher + subscriber, testarea/testmonitor) running on a
 * transport selected at launch through the mo_backend_ops vtable (B-012).
 *
 * Roles run as separate processes against one transport network:
 *   mo_pubsub_demo --role broker    --backend zmq --host localhost --port 6666
 *   mo_pubsub_demo --role publisher --backend zmq --host localhost --port 6666
 *   mo_pubsub_demo --role subscriber --backend zmq --host localhost --port 6666
 *
 * Cyclone DDS tree (B-023): same scenario, no --map (DDS discovers peers);
 * MO_DDS_DOMAIN picks the DDS domain (all three processes must agree):
 *   MO_DDS_DOMAIN=42 mo_pubsub_demo --role broker --backend cyclone
 * The Fast DDS tree (B-031) runs the same scenario with --backend fastdds.
 * Ctrl-C stops; backend stats are printed on exit.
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
#include "pubsub_app.h"
#include "pubsub_app_broker.h"
#include "pubsub_app_mypublisher.h"
#include "pubsub_app_mysubscriber.h"

static mo_backend_t *g_backend;
static volatile sig_atomic_t g_stop = 0;

/* Actor globals referenced by the app (defined here; see pubsub_app.h). */
mal_actor_t *publisher_actor = NULL;
mal_actor_t *subscriber_actor = NULL;
mal_actor_t *broker_actor = NULL;

/* --- app wiring (ported from ccsdsmo_malc_plusdds/test/pubsub_app/src/pubsub_app.c) --- */

static pubsub_app_mypublisher_t *create_publisher_state(mal_uri_t *broker_uri,
    mal_encoder_t *encoder, mal_decoder_t *decoder) {
  mal_blob_t *authentication_id = mal_blob_new(0);
  mal_qoslevel_t qoslevel = MAL_QOSLEVEL_ASSURED;
  mal_uinteger_t priority = 4;
  mal_identifier_list_t *domain = mal_identifier_list_new(0);
  mal_identifier_t *network_zone = mal_identifier_new("Network Zone");
  mal_sessiontype_t session = MAL_SESSIONTYPE_LIVE;
  mal_identifier_t *session_name = mal_identifier_new("LIVE");
  return pubsub_app_mypublisher_new(broker_uri, authentication_id, qoslevel,
                                    priority, domain, network_zone, session,
                                    session_name, encoder, decoder);
}

int pubsub_app_create_publisher(bool verbose, mal_ctx_t *mal_ctx,
                                mal_uri_t *publisher_uri, mal_uri_t *broker_uri,
                                mal_encoder_t *encoder, mal_decoder_t *decoder) {
  (void)verbose;
  publisher_actor = mal_actor_new(mal_ctx, publisher_uri,
      create_publisher_state(broker_uri, encoder, decoder),
      pubsub_app_mypublisher_initialize, pubsub_app_mypublisher_finalize);
  printf(" * mo_pubsub_demo: publisher actor: %s\n", mal_actor_get_uri(publisher_actor));
  return publisher_actor ? 0 : -1;
}

static pubsub_app_mysubscriber_t *create_subscriber_state(mal_uri_t *broker_uri,
    mal_encoder_t *encoder, mal_decoder_t *decoder) {
  mal_blob_t *authentication_id = mal_blob_new(0);
  mal_qoslevel_t qoslevel = MAL_QOSLEVEL_ASSURED;
  mal_uinteger_t priority = 4;
  mal_identifier_list_t *domain = mal_identifier_list_new(0);
  mal_identifier_t *network_zone = mal_identifier_new("Network Zone");
  mal_sessiontype_t session = MAL_SESSIONTYPE_LIVE;
  mal_identifier_t *session_name = mal_identifier_new("LIVE");
  return pubsub_app_mysubscriber_new(broker_uri, authentication_id, qoslevel,
                                     priority, domain, network_zone, session,
                                     session_name, encoder, decoder);
}

int pubsub_app_create_subscriber(bool verbose, mal_ctx_t *mal_ctx,
                                 mal_uri_t *subscriber_uri, mal_uri_t *broker_uri,
                                 mal_encoder_t *encoder, mal_decoder_t *decoder) {
  (void)verbose;
  subscriber_actor = mal_actor_new(mal_ctx, subscriber_uri,
      create_subscriber_state(broker_uri, encoder, decoder),
      pubsub_app_mysubscriber_initialize, pubsub_app_mysubscriber_finalize);
  printf(" * mo_pubsub_demo: subscriber actor: %s\n", mal_actor_get_uri(subscriber_actor));
  return subscriber_actor ? 0 : -1;
}

int pubsub_app_create_broker(bool verbose, mal_ctx_t *mal_ctx,
                             mal_uri_t *consumer_uri, mal_uri_t *provider_uri,
                             mal_uri_t *broker_uri,
                             mal_encoder_t *encoder, mal_decoder_t *decoder) {
  (void)verbose;
  (void)consumer_uri;
  mal_blob_t *authentication_id = mal_blob_new(0);
  mal_qoslevel_t qoslevel = MAL_QOSLEVEL_ASSURED;
  mal_uinteger_t priority = 4;
  mal_identifier_list_t *domain = mal_identifier_list_new(0);
  mal_identifier_t *network_zone = mal_identifier_new("Network Zone");
  mal_sessiontype_t session = MAL_SESSIONTYPE_LIVE;
  mal_identifier_t *session_name = mal_identifier_new("LIVE");

  pubsub_app_broker_t *broker = pubsub_app_broker_new(provider_uri,
      authentication_id, qoslevel, priority, domain, network_zone, session,
      session_name, encoder, decoder);
  if (!broker)
    return -1;
  broker_actor = mal_actor_new(mal_ctx, broker_uri, broker,
      pubsub_app_broker_initialize, pubsub_app_broker_finalize);
  printf(" * mo_pubsub_demo: broker actor: %s\n", mal_actor_get_uri(broker_actor));
  return broker_actor ? 0 : -1;
}

static void on_signal(int sig) {
  (void)sig;
  printf("\nmo_pubsub_demo: stopping...\n");
  g_stop = 1;
  if (g_backend)
    mo_backend_stop(g_backend); /* zmq: unblocks mo_backend_start (zloop) */
}

void pubsub_app_stop_transport(void) {
  g_stop = 1;
  if (g_backend)
    mo_backend_stop(g_backend);
}

/* Any actor of this role still running? NULL-guarded: each role process only
 * creates its own actor(s). Used by the post-start wait loop (B-023). */
static bool any_actor_alive(void) {
  return (publisher_actor && mal_actor_alive(publisher_actor)) ||
         (subscriber_actor && mal_actor_alive(subscriber_actor)) ||
         (broker_actor && mal_actor_alive(broker_actor));
}

static void usage(const char *argv0) {
  fprintf(stderr,
          "usage: %s --role broker|publisher|subscriber [options]\n"
          "  --backend NAME       transport: zmq | cyclone | fastdds (default:\n"
          "                       first available)\n"
          "  --host HOST          transport host (default: localhost; zmq)\n"
          "  --port PORT          zmq: base port; cyclone/fastdds: DDS domain\n"
          "                       fallback (default: 6666)\n"
          "  --map URI=PORT       zmq: route messages for endpoint URI to PORT\n"
          "                       (repeatable; every process must know every\n"
          "                       peer's port). cyclone/fastdds: not needed —\n"
          "                       DDS discovers peers by itself.\n"
          "  cyclone/fastdds: MO_DDS_DOMAIN env overrides the DDS domain, e.g.\n"
          "  MO_DDS_DOMAIN=42 (all processes of one scenario must agree).\n",
          argv0);
}

static mo_map_args_t g_map_args;

static int add_map_entry(const char *arg) {
  return mo_map_args_add(&g_map_args, arg);
}

int main(int argc, char **argv) {
  const char *role = NULL;
  const char *backend_name = NULL;
  const char *host = "localhost";
  const char *port = "6666";
  const char *default_backend;
  mal_ctx_t *mal_ctx;
  mal_uri_t *provider_uri, *consumer_uri, *broker_uri;
  mal_encoder_t *encoder;
  mal_decoder_t *decoder;
  int i;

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
        fprintf(stderr, "mo_pubsub_demo: bad --map '%s' (want URI=PORT)\n",
                argv[i]);
        return 1;
      }
    } else if (strcmp(argv[i], "--map") == 0 && i + 1 < argc) {
      if (add_map_entry(argv[++i]) != 0) {
        fprintf(stderr, "mo_pubsub_demo: bad --map '%s' (want URI=PORT)\n",
                argv[i]);
        return 1;
      }
    } else {
      usage(argv[0]);
      return 1;
    }
  }
  if (!role || (strcmp(role, "broker") && strcmp(role, "publisher") &&
                strcmp(role, "subscriber"))) {
    usage(argv[0]);
    return 1;
  }

  /* CLI demos: line-buffer even when stdout is a pipe, so logs stream. */
  setvbuf(stdout, NULL, _IOLBF, 0);

  /* Logging is opt-in via MO_LOG_* env vars (see docs/MO_LOG.md); the demo only
   * initialises it, so a plain `mo_pubsub_demo --role subscriber` stays quiet
   * unless MO_LOG_LEVEL is set. */
  mo_app_log_start("mo_pubsub_demo", role);

  mo_backend_registry_init();
  default_backend = mo_backend_available("zmq") ? "zmq"
                   : mo_backend_available("cyclone") ? "cyclone"
                   : mo_backend_available("fastdds") ? "fastdds"
                   : NULL;
  if (!backend_name)
    backend_name = default_backend;
  if (!backend_name || !mo_backend_available(backend_name)) {
    fprintf(stderr,
            "mo_pubsub_demo: backend '%s' not compiled in "
            "(available: %s)\n",
            backend_name ? backend_name : "(none)",
            mo_backend_available("zmq") ? "zmq"
            : mo_backend_available("cyclone") ? "cyclone"
            : mo_backend_available("fastdds") ? "fastdds"
            : "none");
    return 1;
  }

  g_backend = mo_backend_create_ex(backend_name, host, port,
                                   mo_map_args_vector(&g_map_args));
  if (!g_backend) {
    fprintf(stderr, "mo_pubsub_demo: cannot create %s backend on %s:%s\n",
            backend_name, host, port);
    return 1;
  }

  /* B-042: start the reporting router before any actor thread exists — the
   * app files note every send/recv through it (see demo/src/app_router.c). */
  mo_app_router_start(backend_name, g_backend);

  mal_ctx = mo_backend_get_mal_ctx(g_backend);
  provider_uri = mal_ctx_create_uri(mal_ctx, "pubsub_app/myprovider");
  consumer_uri = mal_ctx_create_uri(mal_ctx, "pubsub_app/myconsumer");
  broker_uri = mal_ctx_create_uri(mal_ctx, "pubsub_app/broker");
  printf("mo_pubsub_demo: role=%s backend=%s provider=%s broker=%s\n", role,
         backend_name, provider_uri, broker_uri);

  encoder = malbinary_encoder_new(false);
  decoder = malbinary_decoder_new(false);

  if (strcmp(role, "broker") == 0)
    pubsub_app_create_broker(true, mal_ctx, consumer_uri, provider_uri,
                             broker_uri, encoder, decoder);
  else if (strcmp(role, "publisher") == 0)
    pubsub_app_create_publisher(true, mal_ctx, provider_uri, broker_uri,
                                encoder, decoder);
  else
    pubsub_app_create_subscriber(true, mal_ctx, consumer_uri, broker_uri,
                                 encoder, decoder);

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);

  /* zmq: blocks in the transport event loop until mo_backend_stop().
   * cyclone: DDS is middleware-driven, start() returns immediately — wait
   * here instead. Uniform exit rule for both backends (B-023): stop was
   * requested (signal or the app finished its scenario), or every actor of
   * this role is done. */
  if (mo_backend_start(g_backend) != 0) {
    fprintf(stderr, "mo_pubsub_demo: backend start failed\n");
    mo_backend_destroy(g_backend);
    return 1;
  }
  while (!g_stop && any_actor_alive())
    mo_app_sleep_ms(50);

  printf("mo_pubsub_demo: stopped. stats: tx=%llu rx=%llu errors=%llu\n",
         (unsigned long long)g_backend->stats.tx_messages,
         (unsigned long long)g_backend->stats.rx_messages,
         (unsigned long long)g_backend->stats.errors);
  /* B-042: the final partial stats window must reach the log sinks while
   * they are still open — flush before mo_app_log_stop() closes them. */
  mo_app_router_stop();
  mo_app_log_stop("mo_pubsub_demo", role, &g_backend->stats);

  /* Actors live on the mal_ctx owned by the backend: reap them first. A role
   * that was never told to stop (the broker is pure service) must be
   * terminated here or mal_actor_join() would spin forever. */
  mo_app_destroy_actor(mal_ctx, &publisher_actor);
  mo_app_destroy_actor(mal_ctx, &subscriber_actor);
  mo_app_destroy_actor(mal_ctx, &broker_actor);

  mo_backend_destroy(g_backend);
  g_backend = NULL;
  /* B-042: every actor thread is joined now — safe to release the router. */
  mo_app_router_shutdown();
  return 0;
}