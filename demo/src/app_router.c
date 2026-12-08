/*
 * app_router — see demo/include/app_router.h (B-042 / REQ-REP-01).
 *
 * The demo-side glue of the mo_router reporting layer: one static router per
 * process, the live backend as its single slot, and the note_tx/note_rx
 * helpers the ported CNES app files call from their send/recv sites. The
 * vendor transport tree is not touched — a note is placed exactly where the
 * app hands a message to (or takes one from) the backend.
 *
 * Config resolution: MO_ROUTER_CONFIG (env) wins, else the build-time default
 * compiled in by demo/CMakeLists.txt (absolute source-tree path, so the demo
 * works from any working directory). mo_router_load_config treats a missing
 * file as "keep defaults", a malformed one as an error — both leave the demo
 * running, the warning goes to stderr.
 *
 * MIT — mo_dds_app
 */
#include "app_router.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "momaldds/backend_ops.h"

#ifndef MO_ROUTER_DEFAULT_CONFIG
#define MO_ROUTER_DEFAULT_CONFIG "config/mo_dds_router.json"
#endif

static mo_router_t g_router;
static const char *g_slot_name;   /* backend name notes are attributed to */
static volatile int g_started;    /* start() done, stop() not yet called */
static int g_router_live;         /* start() done, shutdown() not yet called */

int mo_app_router_start(const char *backend_name, mo_backend_t *backend) {
  mo_policy_config_t cfg;
  unsigned long long window = 0;
  char err[256];
  const char *path;

  if (g_router_live)
    return 0; /* one router per process; a second start is ignored */
  if (!backend_name || !backend_name[0] || !backend)
    return -1;

  mo_policy_config_default(&cfg);
  path = getenv("MO_ROUTER_CONFIG");
  if (!path || !path[0])
    path = MO_ROUTER_DEFAULT_CONFIG;
  err[0] = '\0';
  if (mo_router_load_config(path, &cfg, &window, err, sizeof err) != 0)
    fprintf(stderr,
            "app_router: config '%s': %s — running on defaults\n", path, err);

  mo_router_init(&g_router, &cfg, window);
  /* The demo creates exactly one backend; it is the slot every note names.
   * (Backends the process did not create stay unregistered: a slot without a
   * live backend could not mirror stats, and the policy divergence it would
   * cause is documented — docs/MO_ROUTER.md §6.) */
  mo_router_add_backend(&g_router, backend_name, backend);
  mo_router_set_instance(&g_router);
  g_slot_name = backend_name;
  g_started = 1;
  g_router_live = 1;
  return 0;
}

void mo_app_router_stop(void) {
  if (!g_router_live)
    return;
  g_started = 0;               /* later notes become no-ops */
  mo_router_flush(&g_router);  /* final partial window -> mo.routing.stats */
  mo_router_set_instance(NULL);
}

void mo_app_router_shutdown(void) {
  if (!g_router_live)
    return;
  g_router_live = 0;
  g_started = 0;
  mo_router_set_instance(NULL);
  mo_router_shutdown(&g_router); /* safe even if stop() already ran */
}

unsigned long long mo_app_router_now_us(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long long)ts.tv_sec * 1000000ull +
         (unsigned long long)(ts.tv_nsec / 1000);
}

void mo_app_router_note_tx(mal_message_t *msg, int send_rc,
                           unsigned long long latency_us) {
  mo_router_t *r = mo_router_instance();
  if (!g_started || !r)
    return;
  mo_router_note_tx(r, g_slot_name, msg, send_rc, latency_us);
}

void mo_app_router_note_rx(void) {
  mo_router_t *r = mo_router_instance();
  if (!g_started || !r)
    return;
  mo_router_note_rx(r, g_slot_name);
}