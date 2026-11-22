/*
 * mo_log_fields — record rendering shared by every log adapter (internal).
 *
 * Kept free of spdlog, sockets and clocks on purpose: the strings a SIEM
 * indexes are produced by pure functions, so the exact wire format is pinned
 * by unit tests (tests/test_log_fields.cpp) instead of by a live sink. The
 * adapter fills mo_log_record_t (timestamp included) and hands the rendered
 * line to the delivery library.
 *
 * MIT — mo_dds_app
 */
#ifndef MO_LOG_FIELDS_H_INCLUDED
#define MO_LOG_FIELDS_H_INCLUDED

#include <stddef.h>

#include "momaldds/mo_log.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Structured-data id for RFC 5424; 32473 is IANA's "documentation" PEN, the
 * conventional choice for private SD-IDs. */
#define MO_LOG_SD_ID "mo@32473"

typedef struct mo_log_record {
  const char *ts;              /* ISO8601 UTC with ms: 2026-11-21T20:31:00.123Z */
  int severity;                /* 0..7 (MO_LOG_*)                                */
  int facility;                /* syslog facility, for the PRI                   */
  const char *app;             /* APP-NAME / "app"                               */
  const char *host;            /* HOST-NAME / "host"                             */
  long pid;
  const char *event;           /* dotted event id; MSGID in syslog               */
  const char *msg;             /* rendered message, may be NULL/empty            */
  const mo_log_field_t *fields;
  size_t n_fields;
} mo_log_record_t;

/* All three write a NUL-terminated line WITHOUT the trailing newline (the sink
 * adds it) and return the length that would have been written, snprintf-style,
 * so a caller can detect truncation. Passing out=NULL/size=0 measures. */
size_t mo_log_format_json(char *out, size_t out_size, const mo_log_record_t *rec);
size_t mo_log_format_rfc5424(char *out, size_t out_size,
                             const mo_log_record_t *rec);
size_t mo_log_format_text(char *out, size_t out_size, const mo_log_record_t *rec);

/* JSON string escaping into out: quotes, backslashes and control characters
 * (\u00XX). Returns the length that would have been written. */
size_t mo_log_json_escape(char *out, size_t out_size, const char *in);

/* "<PRI>" value: facility * 8 + severity (RFC 5424 section 6.2.1). */
int mo_log_priority(int facility, int severity);

/* 1 when `key` is already carried by the record header (ts, severity, event,
 * app, host, pid, msg, facility) or is unnamed/empty — such fields are dropped
 * by all three formatters so a record never carries the same value twice. */
int mo_log_key_is_reserved(const char *key);

#ifdef __cplusplus
}
#endif

#endif /* MO_LOG_FIELDS_H_INCLUDED */
