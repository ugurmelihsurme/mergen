/*
 * Unit tests for mo_log_fields — syslog (RFC 5424) and text renderings, plus
 * the measure/truncate contract every sink relies on.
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
  REQUIRE(need < sizeof(buf));
  return std::string(buf);
}

} // namespace

TEST_CASE("RFC 5424 records are parsible by a syslog collector", "[log][syslog]") {
  mo_log_record_t rec = make_record(MO_LOG_NOTICE);
  const mo_log_field_t fields[] = {{"backend", "zmq"}};
  rec.fields = fields;
  rec.n_fields = 1;

  /* <PRI>1 SP TS SP HOST SP APP SP PID SP MSGID SP [SD] SP MSG */
  CHECK(render(mo_log_format_rfc5424, rec) ==
        "<133>1 2026-11-21T20:31:00.123Z ground-station mo_pubsub_demo 4242 "
        "mo.transport.backend.stop "
        "[mo@32473 severity=\"NOTICE\" event=\"mo.transport.backend.stop\" "
        "backend=\"zmq\"] backend zmq stopped");
}

TEST_CASE("RFC 5424 uses NIL placeholders for missing parts", "[log][syslog]") {
  mo_log_record_t rec;
  std::memset(&rec, 0, sizeof(rec));
  rec.severity = MO_LOG_CRIT;
  rec.facility = 16;
  rec.event = "mo.x";

  CHECK(render(mo_log_format_rfc5424, rec) ==
        "<130>1 - - - 0 mo.x [mo@32473 severity=\"CRIT\" event=\"mo.x\"]");
}

TEST_CASE("RFC 5424 escapes the SD delimiters ] \" and \\", "[log][syslog]") {
  mo_log_record_t rec = make_record(MO_LOG_WARNING);
  const mo_log_field_t fields[] = {{"path", "/a]b\"c\\d"}};
  rec.fields = fields;
  rec.n_fields = 1;

  CHECK(render(mo_log_format_rfc5424, rec).find("path=\"/a\\]b\\\"c\\\\d\"") !=
        std::string::npos);
}

TEST_CASE("text records stay readable for a terminal", "[log][text]") {
  mo_log_record_t rec = make_record(MO_LOG_INFO);
  const mo_log_field_t fields[] = {{"backend", "zmq"}};
  rec.fields = fields;
  rec.n_fields = 1;

  const std::string line = render(mo_log_format_text, rec);

  CHECK(line.find("2026-11-21T20:31:00.123Z") == 0);
  CHECK(line.find("INFO") != std::string::npos);
  CHECK(line.find("mo_pubsub_demo:4242") != std::string::npos);
  CHECK(line.find("backend=zmq") != std::string::npos);
  CHECK(line.find("| backend zmq stopped") != std::string::npos);
}

TEST_CASE("formatters can measure without a buffer", "[log]") {
  const mo_log_record_t rec = make_record(MO_LOG_INFO);

  SECTION("out=NULL returns the length that would have been written") {
    CHECK(mo_log_format_json(NULL, 0, &rec) > 40);
    CHECK(mo_log_format_json(NULL, 0, &rec) ==
          render(mo_log_format_json, rec).size());
    CHECK(mo_log_format_rfc5424(NULL, 0, &rec) ==
          render(mo_log_format_rfc5424, rec).size());
    CHECK(mo_log_format_text(NULL, 0, &rec) == render(mo_log_format_text, rec).size());
  }
  SECTION("a small buffer truncates safely and reports the real length") {
    char tiny[8];
    CHECK(mo_log_format_json(tiny, sizeof(tiny), &rec) > sizeof(tiny));
    CHECK(std::strlen(tiny) < sizeof(tiny));
  }
  SECTION("a NULL record renders nothing") {
    CHECK(mo_log_format_json(NULL, 0, NULL) == 0);
    CHECK(mo_log_format_rfc5424(NULL, 0, NULL) == 0);
    CHECK(mo_log_format_text(NULL, 0, NULL) == 0);
  }
}
