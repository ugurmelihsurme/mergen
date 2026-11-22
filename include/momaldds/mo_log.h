/*
 * mo_log — structured, SIEM-ready logging for the mo_dds core (B-070).
 *
 * The interface is deliberately narrow and pure C: core code, backends and the
 * Phase-3 REST server emit events without knowing which library delivers them.
 * spdlog (vendored, third_party/spdlog) is the current adapter and owns
 * levels, sinks, rotation and delivery; the record schema — timestamps,
 * severity names, JSON escaping, RFC 5424 headers — is ours
 * (maldds/mo_log_fields.c) so a SIEM query never breaks when the adapter does.
 *
 * Output formats (mo_log_config_t::format):
 *   "json"     one object per line — Filebeat/Fluent Bit/Vector/Loki
 *   "rfc5424"  syslog framed with SD-ID mo@32473 — Splunk/QRadar/arcsight
 *   "text"     human readable, for a terminal
 *
 * Common fields: ts (ISO8601 UTC, ms), severity, event (dotted id), app, host,
 * pid, msg, plus any caller-supplied key/value pairs (backend, area, service,
 * operation, correlation_id, size_bytes, latency_us, outcome ...).
 *
 * MIT — mo_dds_app
 */
#ifndef MO_LOG_H_INCLUDED
#define MO_LOG_H_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

/* Syslog severities (RFC 5424 section 6.2.1); the numeric values are the wire
 * values, so no mapping table is needed when shipping events out. */
enum {
  MO_LOG_EMERG = 0,
  MO_LOG_ALERT = 1,
  MO_LOG_CRIT = 2,
  MO_LOG_ERR = 3,
  MO_LOG_WARNING = 4,
  MO_LOG_NOTICE = 5,
  MO_LOG_INFO = 6,
  MO_LOG_DEBUG = 7
};

/* A structured key/value pair. Both strings must outlive the call. */
typedef struct mo_log_field {
  const char *key;
  const char *value;
} mo_log_field_t;

typedef struct mo_log_config {
  int level;                /* emit this severity and below (default INFO)   */
  const char *format;       /* "json" | "rfc5424" | "text" (default "text")  */
  const char *file;         /* rotating log file, NULL disables the sink     */
  unsigned long long rotate_max_bytes; /* default 10 MiB                     */
  unsigned rotate_max_files;           /* default 5                          */
  int console;              /* 1 = also write to stdout (default 1)          */
  const char *syslog_host;  /* NULL disables the syslog sink                 */
  int syslog_port;          /* 514 (udp) / 6514 (tcp-tls collectors)         */
  int syslog_tcp;           /* 1 = RFC 6587 octet-counted TCP, 0 = UDP       */
  const char *app_name;     /* APP-NAME / JSON "app" (default argv0-ish)     */
  const char *host;         /* HOST-NAME override, NULL = gethostname()      */
  int facility;             /* syslog facility for PRI (default 16 = local0) */
} mo_log_config_t;

/* Sensible defaults; always call this before overriding single fields. */
void mo_log_config_default(mo_log_config_t *cfg);

/* Applies MO_LOG_* environment overrides on top of cfg:
 *   MO_LOG_LEVEL=debug|info|notice|warning|err|crit|alert|emerg
 *   MO_LOG_FORMAT=text|json|rfc5424
 *   MO_LOG_FILE=<path>  MO_LOG_MAX_BYTES=<n>  MO_LOG_MAX_FILES=<n>
 *   MO_LOG_SYSLOG=host[:port]  MO_LOG_SYSLOG_PROTO=udp|tcp
 *   MO_LOG_APP=<name>   MO_LOG_HOST=<name>    MO_LOG_FACILITY=<0-23>
 * Unknown values are ignored (a bad deployment must not silence the log).
 * Returns the number of variables applied. */
int mo_log_config_from_env(mo_log_config_t *cfg);

/* Builds the logger. Idempotent: a second call replaces the previous sinks
 * (useful for the REST server re-reading its config). Returns 0 on success,
 * -1 if no sink could be opened (logging then stays a no-op). */
int mo_log_init(const mo_log_config_t *cfg);

/* Falls back to defaults + environment; convenience for tools and demos. */
int mo_log_init_env(const char *app_name);

/* Active sinks as "stdout file:/var/log/mo.log syslog:udp://siem:514", or
 * "disabled" before a successful init. Meant to be logged once at start-up so
 * an operator (or a SIEM dashboard) can tell where a process ships its events.
 * Returns a static buffer valid until the next mo_log_init(). */
const char *mo_log_targets(void);

/* Flushes and drops every sink. Safe to call twice, and safe if never inited. */
void mo_log_shutdown(void);

/* 1 when a record of this severity would be emitted — guard expensive
 * message formatting behind this. */
int mo_log_enabled(int severity);

/* Emits one record. `event` is the stable id a SIEM query keys on
 * ("mo.transport.backend.stop"); NULL is allowed but loses the correlation
 * handle. printf-style message. */
void mo_log_write(int severity, const char *event, const char *fmt, ...);

/* Structured form: fields are appended to the record in order. */
void mo_log_write_fields(int severity, const char *event,
                         const mo_log_field_t *fields, size_t n_fields,
                         const char *fmt, ...);

/* Severity helpers (also used by the tests and the config parser). */
const char *mo_log_severity_name(int severity);
int mo_log_severity_from_name(const char *name); /* -1 when unknown */

#ifdef __cplusplus
}
#endif

#endif /* MO_LOG_H_INCLUDED */
