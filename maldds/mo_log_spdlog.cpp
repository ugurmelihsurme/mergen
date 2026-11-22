/*
 * mo_log_spdlog — adapter: implements the C logging interface (mo_log.h) on
 * top of the vendored spdlog (third_party/spdlog, header-only).
 *
 * Division of labour (see VENDOR.md):
 *   - this file + spdlog: level filtering, sinks, rotation, flushing, delivery
 *   - maldds/mo_log_fields.c: the record schema (timestamp, severity names,
 *     JSON escaping, RFC 5424 header) — pure and unit-tested
 * so a change of adapter cannot change what a SIEM query sees.
 *
 * MIT — mo_dds_app
 */
/* SPDLOG_HEADER_ONLY comes from the CMake target so the vendored headers stay
 * configured in exactly one place. */
#include <spdlog/spdlog.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_sinks.h>
#include <spdlog/sinks/tcp_sink.h>
#include <spdlog/sinks/udp_sink.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#define mo_getpid _getpid
#else
#include <unistd.h>
#define mo_getpid getpid
#endif

#include "momaldds/mo_log.h"
#include "mo_log_fields.h"

/* Renders one record and hands it to every sink. Defined at file scope below,
 * declared here so the public entry points can call it. */
static void emit_record(int severity, const char *event,
                        const mo_log_field_t *fields, size_t n_fields,
                        const char *fmt, va_list ap);

namespace {

const unsigned long long kDefaultMaxBytes = 10ull * 1024 * 1024;
const unsigned kDefaultMaxFiles = 5;
const int kDefaultFacility = 16; /* local0 */
const size_t kLineMax = 4096;

struct LogState {
  bool inited = false;
  int level = MO_LOG_INFO;
  int facility = kDefaultFacility;
  std::string format = "text";
  std::string app = "mo_dds";
  std::string host;
  std::string targets = "disabled"; /* for mo_log_targets() */
  std::shared_ptr<spdlog::logger> logger;
};

/* Intentionally leaked: logging must stay usable from static destructors and
 * from other threads during shutdown (see mo_log_shutdown). */
LogState &state() {
  static LogState *s = new LogState();
  return *s;
}

void utc_iso_ms(char *out, size_t n) {
  using namespace std::chrono;
  const system_clock::time_point now = system_clock::now();
  const long long ms =
      duration_cast<milliseconds>(now.time_since_epoch()).count();
  const std::time_t t = system_clock::to_time_t(now);
  std::tm tmv;
  std::memset(&tmv, 0, sizeof(tmv));
#if defined(_WIN32)
  gmtime_s(&tmv, &t);
#else
  gmtime_r(&t, &tmv);
#endif
  int milli = static_cast<int>(ms % 1000);
  if (milli < 0)
    milli += 1000;
  std::snprintf(out, n, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour,
                tmv.tm_min, tmv.tm_sec, milli);
}

std::string default_host() {
#if defined(_WIN32)
  const char *name = std::getenv("COMPUTERNAME");
  if (name && *name)
    return name;
  return ".";
#else
  char buf[256];
  if (gethostname(buf, sizeof(buf)) == 0) {
    buf[sizeof(buf) - 1] = '\0';
    return buf;
  }
  return ".";
#endif
}

} // namespace

extern "C" {

void mo_log_config_default(mo_log_config_t *cfg) {
  if (!cfg)
    return;
  cfg->level = MO_LOG_INFO;
  cfg->format = "text";
  cfg->file = NULL;
  cfg->rotate_max_bytes = kDefaultMaxBytes;
  cfg->rotate_max_files = kDefaultMaxFiles;
  cfg->console = 1;
  cfg->syslog_host = NULL;
  cfg->syslog_port = 514;
  cfg->syslog_tcp = 0;
  cfg->app_name = NULL;
  cfg->host = NULL;
  cfg->facility = kDefaultFacility;
}

int mo_log_config_from_env(mo_log_config_t *cfg) {
  int applied = 0;
  const char *v;

  if (!cfg)
    return 0;

  v = std::getenv("MO_LOG_LEVEL");
  if (v && *v) {
    const int sev = mo_log_severity_from_name(v);
    if (sev >= 0) {
      cfg->level = sev;
      applied++;
    }
  }
  v = std::getenv("MO_LOG_FORMAT");
  if (v && (!std::strcmp(v, "text") || !std::strcmp(v, "json") ||
            !std::strcmp(v, "rfc5424"))) {
    cfg->format = v;
    applied++;
  }
  v = std::getenv("MO_LOG_FILE");
  if (v && *v) {
    cfg->file = v;
    applied++;
  }
  v = std::getenv("MO_LOG_MAX_BYTES");
  if (v && *v) {
    cfg->rotate_max_bytes = std::strtoull(v, NULL, 10);
    applied++;
  }
  v = std::getenv("MO_LOG_MAX_FILES");
  if (v && *v) {
    cfg->rotate_max_files = (unsigned)std::strtoul(v, NULL, 10);
    applied++;
  }
  v = std::getenv("MO_LOG_SYSLOG");
  if (v && *v) {
    static char hostbuf[256]; /* static: cfg->syslog_host is a bare pointer */
    const char *colon = std::strrchr(v, ':');
    size_t hlen = colon ? (size_t)(colon - v) : std::strlen(v);
    if (hlen >= sizeof(hostbuf))
      hlen = sizeof(hostbuf) - 1;
    std::memcpy(hostbuf, v, hlen);
    hostbuf[hlen] = '\0';
    cfg->syslog_host = hostbuf;
    if (colon && colon[1])
      cfg->syslog_port = std::atoi(colon + 1);
    applied++;
  }
  v = std::getenv("MO_LOG_SYSLOG_PROTO");
  if (v && *v) {
    cfg->syslog_tcp = (!std::strcmp(v, "tcp") || !std::strcmp(v, "TLS")) ? 1 : 0;
    applied++;
  }
  v = std::getenv("MO_LOG_APP");
  if (v && *v) {
    cfg->app_name = v;
    applied++;
  }
  v = std::getenv("MO_LOG_HOST");
  if (v && *v) {
    cfg->host = v;
    applied++;
  }
  v = std::getenv("MO_LOG_FACILITY");
  if (v && *v) {
    const long f = std::strtol(v, NULL, 10);
    if (f >= 0 && f <= 23) {
      cfg->facility = (int)f;
      applied++;
    }
  }
  return applied;
}

} /* extern "C" */

namespace {

/* Builds the sink set for a config; returns 0 when at least one sink opened.
 * Also records what was built in s.targets for mo_log_targets(). */
static int build_sinks(const mo_log_config_t &cfg, LogState &s,
                       std::vector<spdlog::sink_ptr> &sinks) {
  std::string targets;

  if (cfg.file && *cfg.file) {
    try {
      sinks.push_back(std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
          cfg.file,
          static_cast<size_t>(cfg.rotate_max_bytes ? cfg.rotate_max_bytes
                                                 : kDefaultMaxBytes),
          static_cast<size_t>(cfg.rotate_max_files ? cfg.rotate_max_files
                                                  : kDefaultMaxFiles),
          false));
      targets += " file:";
      targets += cfg.file;
    } catch (const std::exception &e) {
      std::fprintf(stderr, "mo_log: file sink '%s' failed: %s\n", cfg.file, e.what());
    }
  }
  if (cfg.console) {
    try {
      sinks.push_back(std::make_shared<spdlog::sinks::stdout_sink_mt>());
      targets += " stdout";
    } catch (const std::exception &) {
      /* a closed stdout must not disable the file sink */
    }
  }
  if (cfg.syslog_host && *cfg.syslog_host) {
    try {
      if (cfg.syslog_tcp) {
        sinks.push_back(std::make_shared<spdlog::sinks::tcp_sink_st>(
            spdlog::sinks::tcp_sink_config(cfg.syslog_host,
                                           cfg.syslog_port ? cfg.syslog_port : 514)));
        targets += " syslog:tcp://" + std::string(cfg.syslog_host) + ":" +
                   std::to_string(cfg.syslog_port ? cfg.syslog_port : 514);
      } else {
        sinks.push_back(std::make_shared<spdlog::sinks::udp_sink_st>(
            spdlog::sinks::udp_sink_config(
                cfg.syslog_host,
                static_cast<uint16_t>(cfg.syslog_port ? cfg.syslog_port : 514))));
        targets += " syslog:udp://" + std::string(cfg.syslog_host) + ":" +
                   std::to_string(cfg.syslog_port ? cfg.syslog_port : 514);
      }
    } catch (const std::exception &e) {
      std::fprintf(stderr, "mo_log: syslog sink %s:%d failed: %s\n",
                   cfg.syslog_host, cfg.syslog_port, e.what());
    }
  }
  if (targets.empty())
    s.targets = "disabled";
  else
    s.targets = targets.substr(1); /* drop the leading space */
  return sinks.empty() ? -1 : 0;
}

} // namespace

extern "C" {

int mo_log_init(const mo_log_config_t *cfg) {
  LogState &s = state();
  mo_log_config_t defaults;
  std::vector<spdlog::sink_ptr> sinks;

  if (!cfg) {
    mo_log_config_default(&defaults);
    cfg = &defaults;
  }

  s.level = cfg->level < 0 || cfg->level > 7 ? MO_LOG_INFO : cfg->level;
  s.facility = cfg->facility < 0 ? kDefaultFacility : cfg->facility;
  s.format = cfg->format && *cfg->format ? cfg->format : "text";
  if (s.format != "json" && s.format != "rfc5424")
    s.format = "text"; /* unknown format: stay readable, never silent */
  s.app = cfg->app_name && *cfg->app_name ? cfg->app_name : "mo_dds";
  s.host = cfg->host && *cfg->host ? cfg->host : default_host();

  if (build_sinks(*cfg, s, sinks) != 0) {
    std::fprintf(stderr, "mo_log: no sink available; logging disabled\n");
    s.targets = "disabled";
    s.inited = false;
    s.logger.reset();
    return -1;
  }

  try {
    s.logger = std::make_shared<spdlog::logger>("mo_dds", sinks.begin(),
                                               sinks.end());
    s.logger->set_pattern("%v"); /* the record is already rendered */
    s.logger->set_level(spdlog::level::trace); /* severity filtering is ours */
    s.logger->flush_on(spdlog::level::trace);
    s.inited = true;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "mo_log: logger creation failed: %s\n", e.what());
    s.inited = false;
    s.logger.reset();
    return -1;
  }
  return 0;
}

extern "C" int mo_log_init_env(const char *app_name) {
  mo_log_config_t cfg;
  mo_log_config_default(&cfg);
  cfg.app_name = app_name;
  mo_log_config_from_env(&cfg);
  return mo_log_init(&cfg);
}

extern "C" const char *mo_log_targets(void) {
  return state().targets.c_str();
}

extern "C" void mo_log_shutdown(void) {
  LogState &s = state();
  if (s.logger) {
    try {
      s.logger->flush();
    } catch (const std::exception &) {
    }
  }
  s.logger.reset();
  s.inited = false;
}

extern "C" int mo_log_enabled(int severity) {
  const LogState &s = state();
  if (!s.inited || severity < 0 || severity > 7)
    return 0;
  return severity <= s.level;
}

void mo_log_write(int severity, const char *event, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  emit_record(severity, event, NULL, 0, fmt, ap);
  va_end(ap);
}

void mo_log_write_fields(int severity, const char *event,
                         const mo_log_field_t *fields, size_t n_fields,
                         const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  emit_record(severity, event, fields, n_fields, fmt, ap);
  va_end(ap);
}

} /* extern "C" */

/* Renders one record and hands it to every sink. Syslog ordering: a larger
 * numeric severity is less urgent, so records above the configured level are
 * dropped (INFO=6 keeps notice..emerg). */
static void emit_record(int severity, const char *event,
                        const mo_log_field_t *fields, size_t n_fields,
                        const char *fmt, va_list ap) {
  LogState &s = state();
  char msg[1024];
  char ts[40];
  char line[kLineMax];
  mo_log_record_t rec;

  if (!s.inited || !s.logger)
    return;
  if (severity < 0)
    severity = MO_LOG_ERR;
  if (severity > 7)
    severity = MO_LOG_DEBUG;
  if (severity > s.level)
    return;

  msg[0] = '\0';
  if (fmt && *fmt)
    std::vsnprintf(msg, sizeof(msg), fmt, ap);

  utc_iso_ms(ts, sizeof(ts));
  std::memset(&rec, 0, sizeof(rec));
  rec.ts = ts;
  rec.severity = severity;
  rec.facility = s.facility;
  rec.app = s.app.c_str();
  rec.host = s.host.c_str();
  rec.pid = static_cast<long>(mo_getpid());
  rec.event = event;
  rec.msg = msg;
  rec.fields = fields;
  rec.n_fields = n_fields;

  if (s.format == "json")
    mo_log_format_json(line, sizeof(line), &rec);
  else if (s.format == "rfc5424")
    mo_log_format_rfc5424(line, sizeof(line), &rec);
  else
    mo_log_format_text(line, sizeof(line), &rec);

  try {
    /* "{}" keeps fmt from interpreting the braces of a JSON record. */
    s.logger->info("{}", line);
    s.logger->flush(); /* SIEM shippers tail the file: a line must land now */
  } catch (const std::exception &) {
    /* never let a logging failure take the transport down */
  }
}


