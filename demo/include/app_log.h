/*
 * app_log — the start/stop logging choreography shared by the demo binaries.
 *
 * Keeps mo_*_demo main() down to two calls, and guarantees every tool reports
 * the same lifecycle events (mo.process.start / mo.process.stop) with the same
 * fields, so one SIEM saved search covers them all.
 *
 * MIT — mo_dds_app
 */
#ifndef APP_LOG_H_INCLUDED
#define APP_LOG_H_INCLUDED

#include "momaldds/backend_ops.h"

/* Initialises logging from MO_LOG_* and (if NOTICE is enabled) emits
 * mo.process.start with role/log targets. Safe to call once per process;
 * a logging failure never stops the transport. */
void mo_app_log_start(const char *app_name, const char *role);

/* Emits mo.process.stop with the backend counters, then flushes the sinks. */
void mo_app_log_stop(const char *app_name, const char *role,
                     const mo_backend_stats_t *stats);

#endif /* APP_LOG_H_INCLUDED */
