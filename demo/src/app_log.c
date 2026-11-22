/*
 * app_log — see demo/include/app_log.h.
 *
 * MIT — mo_dds_app
 */
#include "app_log.h"

#include <stdio.h>
#include <stdlib.h>

#include "momaldds/mo_log.h"

void mo_app_log_start(const char *app_name, const char *role) {
  mo_log_field_t fields[3];
  const char *fmt;

  if (mo_log_init_env(app_name) != 0)
    fprintf(stderr, "%s: logging unavailable, continuing silent\n", app_name);
  if (!mo_log_enabled(MO_LOG_NOTICE))
    return;

  fmt = getenv("MO_LOG_FORMAT");
  fields[0].key = "role";
  fields[0].value = role ? role : "(unset)";
  fields[1].key = "log_targets";
  fields[1].value = mo_log_targets();
  fields[2].key = "log_format";
  fields[2].value = (fmt && *fmt) ? fmt : "text";
  mo_log_write_fields(MO_LOG_NOTICE, "mo.process.start", fields, 3,
                      "%s starting as %s", app_name,
                      role ? role : "(no role)");
}

void mo_app_log_stop(const char *app_name, const char *role,
                     const mo_backend_stats_t *stats) {
  mo_log_field_t fields[3];
  char counts[96];
  char fallback[24];

  if (mo_log_enabled(MO_LOG_NOTICE) && stats) {
    snprintf(counts, sizeof(counts), "tx=%llu rx=%llu errors=%llu",
             (unsigned long long)stats->tx_messages,
             (unsigned long long)stats->rx_messages,
             (unsigned long long)stats->errors);
    snprintf(fallback, sizeof(fallback), "%llu",
             (unsigned long long)stats->fallback_events);
    fields[0].key = "role";
    fields[0].value = role ? role : "(unset)";
    fields[1].key = "stats";
    fields[1].value = counts;
    fields[2].key = "fallback_events";
    fields[2].value = fallback;
    mo_log_write_fields(MO_LOG_NOTICE, "mo.process.stop", fields, 3,
                        "%s (%s) stopping", app_name, role ? role : "(no role)");
  }
  mo_log_shutdown();
}
