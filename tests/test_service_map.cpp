/*
 * Unit tests for mo_service_map — the URI->port resolution every backend uses
 * to route cross-process traffic (B-012). Pure string logic: no transport, no
 * allocation, so each case is a plain input/expected pair.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "momaldds/mo_service_map.h"
}

#include <cstring>

namespace {

/* Convenience: run mo_uri_path_n over a whole C string. */
std::string uri_path(const char *uri) {
  size_t len = 0;
  const char *p = mo_uri_path_n(uri, std::strlen(uri), &len);
  return std::string(p ? p : "", len);
}

} // namespace

TEST_CASE("mo_uri_path_n extracts the path part of a MAL URI", "[service_map]") {
  SECTION("scheme://authority/path") {
    CHECK(uri_path("malzmtp://localhost:6666/pubsub_app/broker") ==
          "pubsub_app/broker");
  }
  SECTION("trailing slashes are ignored") {
    CHECK(uri_path("malzmtp://localhost:6666/pubsub_app/broker/") ==
          "pubsub_app/broker");
    CHECK(uri_path("malzmtp://localhost:6666/pubsub_app/broker///") ==
          "pubsub_app/broker");
  }
  SECTION("authority without a path yields an empty path") {
    CHECK(uri_path("malzmtp://localhost:6666") == "");
  }
  SECTION("a URI without a scheme is treated as a bare path") {
    CHECK(uri_path("pubsub_app/broker") == "pubsub_app/broker");
  }
  SECTION("the caller's length bound is respected") {
    /* Map entries carry the port right after the URI: only the slice up to
     * the '=' is the URI. */
    const char *entry = "malzmtp://localhost:6666/app/svc=6700";
    size_t uri_len = std::strlen("malzmtp://localhost:6666/app/svc");
    size_t len = 0;
    const char *p = mo_uri_path_n(entry, uri_len, &len);
    CHECK(std::string(p, len) == "app/svc");
  }
}

TEST_CASE("mo_uri_path_equal compares paths, not URIs", "[service_map]") {
  CHECK(mo_uri_path_equal("a/b", 3, "a/b", 3) == 1);
  CHECK(mo_uri_path_equal("a/b", 3, "a/bc", 4) == 0);
  CHECK(mo_uri_path_equal("a/b", 3, "a/c", 3) == 0);
  SECTION("empty paths never match") {
    CHECK(mo_uri_path_equal("", 0, "", 0) == 0);
    CHECK(mo_uri_path_equal("a", 1, "", 0) == 0);
  }
}

TEST_CASE("mo_service_map_entry_valid accepts only <uri>=<port>", "[service_map]") {
  CHECK(mo_service_map_entry_valid("malzmtp://h:6666/app/svc=6700") == 1);
  CHECK(mo_service_map_entry_valid("malzmtp://h:6666/app/svc2=6700") == 1);
  CHECK(mo_service_map_entry_valid("app/svc=1") == 1);

  SECTION("missing or empty port") {
    CHECK(mo_service_map_entry_valid("malzmtp://h:6666/app/svc") == 0);
    CHECK(mo_service_map_entry_valid("malzmtp://h:6666/app/svc=") == 0);
  }
  SECTION("non-numeric or out-of-range port") {
    CHECK(mo_service_map_entry_valid("app/svc=abc") == 0);
    CHECK(mo_service_map_entry_valid("app/svc=6700x") == 0);
    CHECK(mo_service_map_entry_valid("app/svc=0") == 0);
    CHECK(mo_service_map_entry_valid("app/svc=65536") == 0);
  }
  SECTION("no endpoint to match against") {
    CHECK(mo_service_map_entry_valid("=6700") == 0);
  }
  SECTION("NULL") { CHECK(mo_service_map_entry_valid(NULL) == 0); }
}

TEST_CASE("mo_service_map_resolve maps an endpoint URI to its port", "[service_map]") {
  const char *map[] = {
      "malzmtp://localhost:6666/pubsub_app/broker=6700",
      "malzmtp://localhost:6666/pubsub_app/myconsumer=6702",
      "malzmtp://localhost:6666/invoke_app/myprovider=6800",
      NULL};

  SECTION("matching path wins over the URI port") {
    CHECK(mo_service_map_resolve(map, "malzmtp://localhost:6666/pubsub_app/broker",
                                6666) == 6700);
  }
  SECTION("the canonical URI port is irrelevant to matching") {
    CHECK(mo_service_map_resolve(map, "malzmtp://10.0.0.9:9999/pubsub_app/myconsumer",
                                6666) == 6702);
  }
  SECTION("a trailing slash still matches") {
    CHECK(mo_service_map_resolve(map, "malzmtp://localhost:6666/invoke_app/myprovider/",
                                6666) == 6800);
  }
  SECTION("unknown endpoint falls back") {
    CHECK(mo_service_map_resolve(map, "malzmtp://localhost:6666/pubsub_app/nobody",
                                6666) == 6666);
  }
  SECTION("no map at all falls back") {
    CHECK(mo_service_map_resolve(NULL, "malzmtp://localhost:6666/app/svc", 6666) ==
          6666);
  }
  SECTION("NULL uri falls back") {
    CHECK(mo_service_map_resolve(map, NULL, 4242) == 4242);
  }
}

TEST_CASE("mo_service_map_resolve ignores malformed entries", "[service_map]") {
  const char *map[] = {"garbage", "app/svc=notaport", "app/svc=7000", NULL};
  CHECK(mo_service_map_resolve(map, "malzmtp://h:6666/app/svc", 6666) == 7000);
}

TEST_CASE("mo_service_map_resolve lets a later entry override", "[service_map]") {
  /* Operators append an override without editing earlier lines. */
  const char *map[] = {"malzmtp://h:6666/app/svc=7000",
                       "malzmtp://h:6666/app/svc=7100", NULL};
  CHECK(mo_service_map_resolve(map, "malzmtp://h:6666/app/svc", 6666) == 7100);
}

TEST_CASE("service paths ending in digits resolve to the right port",
          "[service_map][regression]") {
  /* Regression: entries used to be "<uri><port>" with no separator, so
   * "app/svc2" + "6700" parsed as URI "app/svc" with port 26700. */
  const char *map[] = {"malzmtp://h:6666/app/svc=7000",
                       "malzmtp://h:6666/app/svc2=2700", NULL};

  CHECK(mo_service_map_resolve(map, "malzmtp://h:6666/app/svc2", 6666) == 2700);
  CHECK(mo_service_map_resolve(map, "malzmtp://h:6666/app/svc", 6666) == 7000);
}
