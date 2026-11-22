/*
 * Unit tests for mo_log_fields — the SIEM-facing record schema (JSON side).
 *
 * The timestamp is part of the record (not read from a clock here), which is
 * what makes the wire format assertable byte for byte. These tests ARE the
 * contract a SIEM query is written against: changing an expectation here means
 * changing what Splunk/QRadar/ELK dashboards see.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "mo_log_fields.h"
}

#include <cstring>
#include <string>

namespace {

const char *const TS = "2026-11-21T20:31:00.123Z";

mo_log_record_t make_record(int severity) {
  mo_log_record_t rec;
  std::memset(&rec, 0, sizeof(rec));
  rec.ts = TS;
  rec.severity = severity;
  rec.facility = 16; /* local0 */
  rec.app = "mo_pubsub_demo";
  rec.host = "ground-station";
  rec.pid = 4242;
  rec.event = "mo.transport.backend.stop";
  rec.msg = "backend zmq stopped";
  return rec;
}

std::string render(size_t (*fmt)(char *, size_t, const mo_log_record_t *),
                   const mo_log_record_t &rec) {
  char buf[512];
  const size_t need = fmt(buf, sizeof(buf), &rec);
  REQUIRE(need < sizeof(buf)); /* the fixture must stay small */
  return std::string(buf);
}

} // namespace

/* mo_log_severity_name() returns a const char* that lives in the library, while
 * the literal on the right lives in this translation unit. Comparing them with
 * == compares POINTERS: a static build merges the two literals to one address
 * and the check passes by accident, a shared build does not and the same test
 * turns red for a reason that has nothing to do with the code under test.
 * Comparing through std::string pins the *content*, which is what we mean. */
static std::string sev(int severity) {
  return std::string(mo_log_severity_name(severity));
}

TEST_CASE("mo_log_severity_name maps syslog severities", "[log][severity]") {
  CHECK(sev(MO_LOG_ERR) == "ERR");
  CHECK(sev(MO_LOG_WARNING) == "WARNING");
  CHECK(sev(MO_LOG_INFO) == "INFO");
  CHECK(sev(MO_LOG_DEBUG) == "DEBUG");
  SECTION("out of range falls back to DEBUG rather than crashing") {
    CHECK(sev(-1) == "DEBUG");
    CHECK(sev(99) == "DEBUG");
  }
}

TEST_CASE("mo_log_severity_from_name accepts operator spellings", "[log][severity]") {
  CHECK(mo_log_severity_from_name("err") == MO_LOG_ERR);
  CHECK(mo_log_severity_from_name("error") == MO_LOG_ERR);
  CHECK(mo_log_severity_from_name("warning") == MO_LOG_WARNING);
  CHECK(mo_log_severity_from_name("warn") == MO_LOG_WARNING);
  CHECK(mo_log_severity_from_name("info") == MO_LOG_INFO);
  CHECK(mo_log_severity_from_name("debug") == MO_LOG_DEBUG);
  CHECK(mo_log_severity_from_name("trace") == MO_LOG_DEBUG);
  SECTION("unknown names are rejected so the caller keeps its default") {
    CHECK(mo_log_severity_from_name("verbose") == -1);
    CHECK(mo_log_severity_from_name("") == -1);
    CHECK(mo_log_severity_from_name(NULL) == -1);
  }
}

TEST_CASE("mo_log_priority builds the RFC 5424 PRI", "[log][syslog]") {
  CHECK(mo_log_priority(16, 6) == 134); /* local0.info */
  CHECK(mo_log_priority(16, 3) == 131); /* local0.err  */
  CHECK(mo_log_priority(0, 0) == 0);    /* kern.emerg  */
  SECTION("out of range is clamped, never negative") {
    CHECK(mo_log_priority(-1, 6) == 6);
    CHECK(mo_log_priority(16, 42) == 16 * 8 + 7);
  }
}

TEST_CASE("mo_log_json_escape escapes what JSON forbids", "[log][json]") {
  char buf[128];

  CHECK(mo_log_json_escape(buf, sizeof(buf), "plain") == 5);
  CHECK(std::string(buf) == "plain");

  mo_log_json_escape(buf, sizeof(buf), "quote\"back\\slash");
  CHECK(std::string(buf) == "quote\\\"back\\\\slash");

  mo_log_json_escape(buf, sizeof(buf), "line\nbreak\ttab");
  CHECK(std::string(buf) == "line\\nbreak\\ttab");

  SECTION("control characters become \\u00XX") {
    char ctl[2];
    ctl[0] = (char)0x01;
    ctl[1] = '\0';
    mo_log_json_escape(buf, sizeof(buf), ctl);
    CHECK(std::string(buf) == "\\u0001");
  }
  SECTION("NULL behaves like the empty string") {
    CHECK(mo_log_json_escape(buf, sizeof(buf), NULL) == 0);
    CHECK(std::string(buf) == "");
  }
}

TEST_CASE("JSON records carry the schema on exactly one line", "[log][json]") {
  const mo_log_record_t rec = make_record(MO_LOG_INFO);

  CHECK(render(mo_log_format_json, rec) ==
        "{\"ts\":\"2026-11-21T20:31:00.123Z\",\"severity\":\"INFO\","
        "\"event\":\"mo.transport.backend.stop\",\"app\":\"mo_pubsub_demo\","
        "\"host\":\"ground-station\",\"pid\":4242,"
        "\"msg\":\"backend zmq stopped\"}");
}

TEST_CASE("JSON records append structured fields", "[log][json]") {
  mo_log_record_t rec = make_record(MO_LOG_ERR);
  const mo_log_field_t fields[] = {{"backend", "zmq"},
                                   {"area", "1"},
                                   {"operation", "PDU-BIND"},
                                   {"msg", "must be ignored"},
                                   {NULL, NULL},
                                   {"dropped", NULL}};
  rec.fields = fields;
  rec.n_fields = sizeof(fields) / sizeof(fields[0]);

  const std::string line = render(mo_log_format_json, rec);

  CHECK(line.find("\"backend\":\"zmq\"") != std::string::npos);
  CHECK(line.find("\"area\":\"1\"") != std::string::npos);
  CHECK(line.find("\"operation\":\"PDU-BIND\"") != std::string::npos);
  SECTION("empty fields and the reserved msg key are skipped") {
    CHECK(line.find("dropped") == std::string::npos);
    CHECK(line.find("must be ignored") == std::string::npos);
  }
  SECTION("the rendered msg stays last and appears once") {
    CHECK(line.find("\"msg\"") > line.find("\"backend\""));
    CHECK(line.rfind("\"msg\"") == line.find("\"msg\""));
  }
}

TEST_CASE("JSON records escape hostile values", "[log][json]") {
  mo_log_record_t rec = make_record(MO_LOG_WARNING);
  const mo_log_field_t fields[] = {{"target", "a\"b\\c"}};
  rec.fields = fields;
  rec.n_fields = 1;
  rec.event = NULL; /* unnamed event falls back to the placeholder */

  const std::string line = render(mo_log_format_json, rec);

  CHECK(line.find("\"target\":\"a\\\"b\\\\c\"") != std::string::npos);
  CHECK(line.find("\"event\":\"mo.log.unnamed\"") != std::string::npos);
}

TEST_CASE("reserved header keys are never duplicated by a field",
          "[log][json][syslog]") {
  /* Regression: a backend logged its bind address as "host", which collided
   * with the record's HOST-NAME and produced a duplicate JSON key — a record a
   * strict collector rejects or, worse, indexes with a lost value. */
  mo_log_record_t rec = make_record(MO_LOG_INFO);
  const mo_log_field_t fields[] = {{"host", "localhost"},
                                   {"pid", "1"},
                                   {"severity", "BOGUS"},
                                   {"event", "mo.other.event"},
                                   {"ts", "1970-01-01T00:00:00.000Z"},
                                   {"app", "other"},
                                   {"facility", "0"},
                                   {"msg", "not the message"},
                                   {"bind_host", "localhost"}};
  rec.fields = fields;
  rec.n_fields = sizeof(fields) / sizeof(fields[0]);

  SECTION("JSON: each header key appears exactly once, field is dropped") {
    const std::string line = render(mo_log_format_json, rec);
    const char *const keys[] = {"ts", "severity", "event", "app",
                                "host", "pid",      "msg"};

    for (const char *k : keys) {
      const std::string needle = std::string("\"") + k + "\":";
      CHECK(line.find(needle) == line.rfind(needle));
    }
    CHECK(line.find("\"severity\":\"INFO\"") != std::string::npos);
    CHECK(line.find("BOGUS") == std::string::npos);
    CHECK(line.find("1970-01-01") == std::string::npos);
    SECTION("non-colliding fields still pass through") {
      CHECK(line.find("\"bind_host\":\"localhost\"") != std::string::npos);
    }
  }
  SECTION("syslog SD: no second entry for a header value") {
    const std::string line = render(mo_log_format_rfc5424, rec);

    CHECK(line.find(" severity=\"INFO\"") != std::string::npos);
    CHECK(line.find(" severity=\"INFO\"",
                    line.find(" severity=\"INFO\"") + 1) == std::string::npos);
    CHECK(line.find(" event=\"mo.other.event\"") == std::string::npos);
    CHECK(line.find(" bind_host=\"localhost\"") != std::string::npos);
  }
  SECTION("text stays consistent with the machine-readable formats") {
    const std::string line = render(mo_log_format_text, rec);

    CHECK(line.find("BOGUS") == std::string::npos);
    /* leading space = whole key: " host=" must not match " bind_host=" */
    CHECK(line.find(" host=localhost") == std::string::npos);
    CHECK(line.find(" bind_host=localhost") != std::string::npos);
  }
}

TEST_CASE("mo_log_key_is_reserved names the header keys", "[log]") {
  const char *const reserved[] = {"ts",     "severity", "event", "app",
                                  "host",   "pid",      "msg",   "facility"};
  const char *const free_keys[] = {"backend", "bind_host", "area", "service",
                                   "operation", "correlation_id", "size_bytes",
                                   "latency_us", "outcome", "url"};

  for (const char *k : reserved)
    CHECK(mo_log_key_is_reserved(k) == 1);
  for (const char *k : free_keys)
    CHECK(mo_log_key_is_reserved(k) == 0);
  SECTION("unnamed fields are skipped too") {
    CHECK(mo_log_key_is_reserved(NULL) == 1);
    CHECK(mo_log_key_is_reserved("") == 1);
  }
  SECTION("the guard is exact, not a prefix match") {
    CHECK(mo_log_key_is_reserved("hostname") == 0);
    CHECK(mo_log_key_is_reserved("timestamp") == 0);
    CHECK(mo_log_key_is_reserved("severity_name") == 0);
  }
}
