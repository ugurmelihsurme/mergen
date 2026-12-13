# Unit tests (Catch2 v2, vendored in third_party/catch2 — see its UPSTREAM.md).
#
# Rule: unit tests cover pure logic only (no sockets, no transport, no sleeps),
# so this target builds and runs in every configuration — including builds with
# every transport OFF. Behaviour that needs a live transport stays in the
# multi-process demos (demo/), which are the integration layer.
add_executable(mo_unit_tests
    test_main.cpp
    test_service_map.cpp
    test_map_args.cpp
    test_log_fields.cpp
    test_log_syslog.cpp
    test_policy.cpp
    test_policy_config.cpp
    test_dds_core.cpp
    test_router.cpp
    test_bench_stats.cpp
    test_maldds.cpp
    test_rest_core.cpp
    ${CMAKE_SOURCE_DIR}/maldds/mo_service_map.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_policy.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_policy_config.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_dds_core.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_router.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_bench_stats.c
    ${CMAKE_SOURCE_DIR}/third_party/cjson/cJSON.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_log_fields.c
    ${CMAKE_SOURCE_DIR}/demo/src/map_args.c
    ${CMAKE_SOURCE_DIR}/rest/mo_rest_core.cpp
)

target_include_directories(mo_unit_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/catch2/single_include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/demo/include
    ${CMAKE_SOURCE_DIR}/maldds
    ${CMAKE_SOURCE_DIR}/rest
    ${CMAKE_SOURCE_DIR}/third_party/cjson
)

# test_dds_core.cpp exercises the pure malbinary codec (B-022): link the
# vendor mal/malbinary targets in every configuration (their PUBLIC include
# dirs propagate the mal*.h headers the codec needs).
target_link_libraries(mo_unit_tests PRIVATE mal malbinary momaldds)

# mo_router_t carries a pthread mutex (the emit layer locks; the pure core
# does not). Link Threads explicitly rather than relying on glibc >= 2.34's
# libc-absorbed pthreads.
find_package(Threads REQUIRED)
target_link_libraries(mo_unit_tests PRIVATE Threads::Threads)

add_test(NAME mo_unit_tests COMMAND mo_unit_tests)

# B-021 smoke: real in-process DDS round-trip; only exists when the Cyclone
# backend is compiled in (the file needs the mo_dds lib + ddsc).
if(MO_TRANSPORT_DDS_CYCLONE)
    target_sources(mo_unit_tests PRIVATE test_backend_cyclone.cpp)
    target_link_libraries(mo_unit_tests PRIVATE mo_dds)
endif()

# B-031 smoke: same contract on the Fast DDS backend (needs mo_dds + fastdds).
if(MO_TRANSPORT_DDS_FASTDDS)
    target_sources(mo_unit_tests PRIVATE test_backend_fastdds.cpp)
    target_link_libraries(mo_unit_tests PRIVATE mo_dds)
endif()

# Records consistency: BACKLOG/REQUIREMENTS bookkeeping is re-counted by
# scripts/check_tracking.sh. A stale count, a phase header that disagrees with
# its items, a DONE without evidence or an open item without a next step all
# break the build's test run — records rot is a test failure, not an opinion.
find_program(BASH_PROGRAM bash)
if(BASH_PROGRAM)
    # B-061 packaging gate (REQ-DEPLOY-01): install the tree under test into a
    # scratch prefix, then a fresh consumer project must find_package(moMalDDS),
    # link moMalDDS::momaldds, build and RUN — the deploy package has to be
    # consumable exactly the way DEPLOY.md promises, in every configuration.
    add_test(NAME consumer_install
             COMMAND "${BASH_PROGRAM}" "${CMAKE_SOURCE_DIR}/tests/run_install_consumer_test.sh"
                     "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
    add_test(NAME tracking
             COMMAND "${BASH_PROGRAM}" "${CMAKE_SOURCE_DIR}/scripts/check_tracking.sh" "${CMAKE_SOURCE_DIR}")
    # Vendored tree completeness: an ignore rule must never silently drop vendor
    # sources (air-gapped build depends on it). Skips itself outside a git checkout.
    add_test(NAME vendor_complete
             COMMAND "${BASH_PROGRAM}" "${CMAKE_SOURCE_DIR}/scripts/check_vendor_complete.sh" "${CMAKE_SOURCE_DIR}")
    # Test hygiene: a `const char *` compared to a literal with == pins an
    # ADDRESS, not content — it passes in a static build and fails in a shared
    # one against unchanged code. Measured once; guarded from now on.
    add_test(NAME test_hygiene
             COMMAND "${BASH_PROGRAM}" "${CMAKE_SOURCE_DIR}/scripts/check_test_hygiene.sh" "${CMAKE_SOURCE_DIR}")
    # Third-party notices (REQ-LIC-01 / B-063): the deploy package ships
    # statically linked vendor code, so the notices file must exist, cover
    # every vendored component, and be wired into package.sh/ps1.
    add_test(NAME notices
             COMMAND "${BASH_PROGRAM}" "${CMAKE_SOURCE_DIR}/scripts/check_notices.sh" "${CMAKE_SOURCE_DIR}")
else()
    message(STATUS "bash not found: BACKLOG consistency check (tracking) skipped")
endif()
