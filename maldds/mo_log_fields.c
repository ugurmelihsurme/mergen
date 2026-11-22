/*
 * mo_log_fields — see mo_log_fields.h
 * MIT — mo_dds_app
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "mo_log_fields.h"

/* Append-style cursor over a fixed buffer; mirrors snprintf semantics (the
 * returned count is what would have been written, so truncation is visible). */
typedef struct {
  char *out;
  size_t size;
  size_t len;
} writer_t;

static void w_init(writer_t *w, char *out, size_t size) {
  w->out = out;
  w->size = size;
  w->len = 0;
  if (out && size)
    out[0] = '\0';
}

static void w_addf(writer_t *w, const char *fmt, ...) {
  va_list ap;
  int n;

  va_start(ap, fmt);
  if (w->out && w->len < w->size)
    n = vsnprintf(w->out + w->len, w->size - w->len, fmt, ap);
  else
    n = vsnprintf(NULL, 0, fmt, ap);
  va_end(ap);

  if (n > 0)
    w->len += (size_t)n;
}

static void w_add_raw(writer_t *w, const char *s) {
  if (!s)
    return;
  if (w->out && w->len < w->size)
    snprintf(w->out + w->len, w->size - w->len, "%s", s);
  w->len += strlen(s);
}

/* JSON string escaping, without the surrounding quotes. */
static void w_add_json_escaped(writer_t *w, const char *in) {
  static const char HEX[] = "0123456789abcdef";
  const unsigned char *p;

  for (p = (const unsigned char *)in; p && *p; p++) {
    switch (*p) {
    case '"':  w_addf(w, "\\\""); break;
    case '\\': w_addf(w, "\\\\"); break;
    case '\b': w_addf(w, "\\b"); break;
    case '\f': w_addf(w, "\\f"); break;
    case '\n': w_addf(w, "\\n"); break;
    case '\r': w_addf(w, "\\r"); break;
    case '\t': w_addf(w, "\\t"); break;
    default:
      if (*p < 0x20)
        w_addf(w, "\\u00%c%c", HEX[*p >> 4], HEX[*p & 0xF]);
      else {
        char buf[2];
        buf[0] = (char)*p;
        buf[1] = '\0';
        w_add_raw(w, buf); /* single byte, no format interpretation */
      }
    }
  }
}

static void w_add_json_string(writer_t *w, const char *in) {
  w_addf(w, "\"");
  w_add_json_escaped(w, in ? in : "");
  w_addf(w, "\"");
}

/* RFC 5424 6.3.3: '"', '\' and ']' must be escaped in an SD parameter value. */
static void w_add_sd_value(writer_t *w, const char *in) {
  const char *p;

  w_addf(w, "\"");
  for (p = in ? in : ""; *p; p++) {
    if (*p == '"' || *p == '\\' || *p == ']')
      w_addf(w, "\\%c", *p);
    else if ((unsigned char)*p < 0x20)
      w_addf(w, " "); /* not allowed on the wire */
    else
      w_addf(w, "%c", *p);
  }
  w_addf(w, "\"");
}

size_t mo_log_json_escape(char *out, size_t out_size, const char *in) {
  writer_t w;
  w_init(&w, out, out_size);
  w_add_json_escaped(&w, in ? in : "");
  return w.len;
}

int mo_log_priority(int facility, int severity) {
  if (facility < 0)
    facility = 0;
  if (severity < 0 || severity > 7)
    severity = 7;
  return facility * 8 + severity;
}

static const char *const SEVERITY_NAMES[8] = {
    "EMERG", "ALERT", "CRIT", "ERR", "WARNING", "NOTICE", "INFO", "DEBUG"};

const char *mo_log_severity_name(int severity) {
  if (severity < 0 || severity > 7)
    return "DEBUG";
  return SEVERITY_NAMES[severity];
}

int mo_log_severity_from_name(const char *name) {
  static const char *const aliases[] = {
      "emerg", "emergency", "alert", "crit", "critical", "err", "error",
      "warn", "warning", "notice", "info", "informational", "debug", "trace"};
  static const int values[] = {0, 0, 1, 2, 2, 3, 3, 4, 4, 5, 6, 6, 7, 7};
  size_t i;

  if (!name)
    return -1;
  for (i = 0; i < sizeof(values) / sizeof(values[0]); i++)
    if (strcmp(name, aliases[i]) == 0)
      return values[i];
  return -1;
}

/* ---- record formatters ------------------------------------------------- */

/* Record keys every format already emits from the record header. A caller that
 * passes one of these as a structured field (the classic: a backend logging its
 * bind address as "host") would otherwise produce a duplicate JSON key or a
 * second syslog SD entry for a value the collector already has — so the field
 * is dropped instead. Kept in one place, and asserted by the unit tests,
 * because a SIEM query is written against exactly this set. */
static const char *const RESERVED_KEYS[] = {"ts",    "severity", "event",
                                            "app",   "host",     "pid",
                                            "msg",   "facility", 0};

int mo_log_key_is_reserved(const char *key) {
  size_t i;

  if (!key || !key[0])
    return 1; /* nothing to name: skip silently */
  for (i = 0; RESERVED_KEYS[i]; i++)
    if (strcmp(key, RESERVED_KEYS[i]) == 0)
      return 1;
  return 0;
}

size_t mo_log_format_json(char *out, size_t size, const mo_log_record_t *rec) {
  writer_t w;
  size_t i;

  w_init(&w, out, size);
  if (!rec)
    return 0;

  w_addf(&w, "{\"ts\":");
  w_add_json_string(&w, rec->ts ? rec->ts : "");
  w_addf(&w, ",\"severity\":");
  w_add_json_string(&w, mo_log_severity_name(rec->severity));
  w_addf(&w, ",\"event\":");
  w_add_json_string(&w, rec->event && *rec->event ? rec->event : "mo.log.unnamed");
  w_addf(&w, ",\"app\":");
  w_add_json_string(&w, rec->app ? rec->app : "");
  w_addf(&w, ",\"host\":");
  w_add_json_string(&w, rec->host ? rec->host : "");
  w_addf(&w, ",\"pid\":%ld", rec->pid);

  for (i = 0; i < rec->n_fields && rec->fields; i++) {
    if (!rec->fields[i].value || mo_log_key_is_reserved(rec->fields[i].key))
      continue; /* unnamed, empty or already in the header */
    w_addf(&w, ",");
    w_add_json_string(&w, rec->fields[i].key);
    w_addf(&w, ":");
    w_add_json_string(&w, rec->fields[i].value);
  }

  if (rec->msg && *rec->msg) {
    w_addf(&w, ",\"msg\":");
    w_add_json_string(&w, rec->msg);
  }
  w_addf(&w, "}");
  return w.len;
}

size_t mo_log_format_rfc5424(char *out, size_t size, const mo_log_record_t *rec) {
  writer_t w;
  size_t i;

  w_init(&w, out, size);
  if (!rec)
    return 0;

  /* <PRI>1 SP TIMESTAMP SP HOSTNAME SP APP-NAME SP PROCID SP MSGID SP SD */
  w_addf(&w, "<%d>1 ", mo_log_priority(rec->facility, rec->severity));
  w_addf(&w, "%s ", rec->ts && *rec->ts ? rec->ts : "-");
  w_addf(&w, "%s ", rec->host && *rec->host ? rec->host : "-");
  w_addf(&w, "%s ", rec->app && *rec->app ? rec->app : "-");
  w_addf(&w, "%ld ", rec->pid > 0 ? rec->pid : 0);
  w_addf(&w, "%s ", rec->event && *rec->event ? rec->event : "-");

  /* Everything a SIEM query touches rides inside one SD element, so a
   * collector that stores only structured data still has the schema. */
  w_addf(&w, "[%s", MO_LOG_SD_ID);
  w_addf(&w, " severity=");
  w_add_sd_value(&w, mo_log_severity_name(rec->severity));
  if (rec->event && *rec->event) {
    w_addf(&w, " event=");
    w_add_sd_value(&w, rec->event);
  }
  for (i = 0; i < rec->n_fields && rec->fields; i++) {
    if (mo_log_key_is_reserved(rec->fields[i].key) || !rec->fields[i].value)
      continue;
    w_addf(&w, " %s=", rec->fields[i].key);
    w_add_sd_value(&w, rec->fields[i].value);
  }
  w_addf(&w, "]");

  if (rec->msg && *rec->msg) {
    w_addf(&w, " ");
    w_add_raw(&w, rec->msg);
  }
  return w.len;
}

size_t mo_log_format_text(char *out, size_t size, const mo_log_record_t *rec) {
  writer_t w;
  size_t i;

  w_init(&w, out, size);
  if (!rec)
    return 0;

  w_addf(&w, "%s %-7s [%s:%ld] %s", rec->ts && *rec->ts ? rec->ts : "-",
         mo_log_severity_name(rec->severity), rec->app && *rec->app ? rec->app : "-",
         rec->pid, rec->event && *rec->event ? rec->event : "mo.log.unnamed");

  for (i = 0; i < rec->n_fields && rec->fields; i++) {
    if (mo_log_key_is_reserved(rec->fields[i].key) || !rec->fields[i].value)
      continue;
    w_addf(&w, " %s=%s", rec->fields[i].key, rec->fields[i].value);
  }
  if (rec->msg && *rec->msg) {
    w_addf(&w, " | ");
    w_add_raw(&w, rec->msg);
  }
  return w.len;
}

