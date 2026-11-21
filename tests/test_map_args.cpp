/*
 * Unit tests for map_args — the "--map URI=PORT" collector shared by the demo
 * binaries. Keeps the CLI contract (validation + NULL-terminated vector handed
 * to mo_backend_create_ex) pinned down.
 *
 * MIT — mo_dds_app
 */
#include "catch2/catch.hpp"

extern "C" {
#include "map_args.h"
}

TEST_CASE("mo_map_args_add accepts well-formed entries", "[map_args]") {
  mo_map_args_t args = {};
  REQUIRE(mo_map_args_add(&args, "malzmtp://h:6666/app/svc=6700") == 0);
  CHECK(args.count == 1);
  CHECK(std::string(args.entries[0]) == "malzmtp://h:6666/app/svc=6700");
  CHECK(args.entries[1] == nullptr); /* stays NULL-terminated */
}

TEST_CASE("mo_map_args_add rejects malformed entries", "[map_args]") {
  mo_map_args_t args = {};

  CHECK(mo_map_args_add(&args, "malzmtp://h:6666/app/svc") == -1); /* no port */
  CHECK(mo_map_args_add(&args, "malzmtp://h:6666/app/svc=x") == -1);
  CHECK(mo_map_args_add(&args, "=6700") == -1);
  CHECK(mo_map_args_add(&args, NULL) == -1);
  CHECK(mo_map_args_add(NULL, "app/svc=6700") == -1);
  CHECK(args.count == 0);
}

TEST_CASE("mo_map_args_add stops at capacity", "[map_args]") {
  mo_map_args_t args = {};
  for (unsigned i = 0; i < MO_MAX_MAP; i++)
    REQUIRE(mo_map_args_add(&args, "malzmtp://h:6666/app/svc=6700") == 0);

  CHECK(mo_map_args_add(&args, "malzmtp://h:6666/app/one-more=6701") == -1);
  CHECK(args.count == MO_MAX_MAP);
  CHECK(args.entries[MO_MAX_MAP] == nullptr); /* vector still terminated */
}

TEST_CASE("mo_map_args_vector exposes the map or NULL", "[map_args]") {
  mo_map_args_t args = {};

  SECTION("empty set yields NULL, so the backend keeps its default mapping") {
    CHECK(mo_map_args_vector(&args) == NULL);
    CHECK(mo_map_args_vector(NULL) == NULL);
  }
  SECTION("entries are handed over as a NULL-terminated map") {
    REQUIRE(mo_map_args_add(&args, "app/a=6700") == 0);
    REQUIRE(mo_map_args_add(&args, "app/b=6702") == 0);
    mo_service_map_t map = mo_map_args_vector(&args);
    REQUIRE(map != NULL);
    CHECK(map[2] == NULL);
    CHECK(mo_service_map_resolve(map, "malzmtp://h:6666/app/b", 6666) == 6702);
  }
}
