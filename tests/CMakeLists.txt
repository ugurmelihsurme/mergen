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
    ${CMAKE_SOURCE_DIR}/maldds/mo_service_map.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_policy.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_policy_config.c
    ${CMAKE_SOURCE_DIR}/third_party/cjson/cJSON.c
    ${CMAKE_SOURCE_DIR}/maldds/mo_log_fields.c
    ${CMAKE_SOURCE_DIR}/demo/src/map_args.c
)

target_include_directories(mo_unit_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/catch2/single_include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/demo/include
    ${CMAKE_SOURCE_DIR}/maldds
    ${CMAKE_SOURCE_DIR}/third_party/cjson
)

add_test(NAME mo_unit_tests COMMAND mo_unit_tests)
