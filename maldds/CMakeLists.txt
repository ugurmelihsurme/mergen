# mo_dds_app core: backend vtable + registry (+ Phase-2 router/policy here).
# Static, header-only today; becomes libmomaldds in Phase 3 (B-051/B-061).
add_library(mo_dds STATIC
    backend_registry.c
    mo_service_map.c
    mo_policy.c
    mo_policy_config.c
    ${CMAKE_SOURCE_DIR}/third_party/cjson/cJSON.c
    mo_log_fields.c
    mo_log_spdlog.cpp
    mo_dds_core.c
    mo_router.c
    mo_router_emit.c
    mo_bench_stats.c
)

target_include_directories(mo_dds PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
)

# Structured logging (B-070): spdlog is vendored header-only, so it adds no
# install step; the record schema stays in mo_log_fields.c (pure C, tested).
target_include_directories(mo_dds PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/spdlog/include
    ${CMAKE_SOURCE_DIR}/third_party/cjson
)
target_compile_definitions(mo_dds PRIVATE SPDLOG_HEADER_ONLY)

find_package(Threads REQUIRED)
target_link_libraries(mo_dds PUBLIC Threads::Threads)
if(WIN32)
    # spdlog's UDP/TCP sinks and gethostname need Winsock on Windows.
    target_link_libraries(mo_dds PUBLIC ws2_32)
endif()

target_link_libraries(mo_dds PUBLIC mal)
# mo_dds_core (v1 payload codec, B-021) is transport-agnostic: it is compiled
# in EVERY configuration (unit-test policy: pure-logic tests run with all
# transports OFF). malbinary is always built by the vendor tree, so link it
# unconditionally; the Cyclone gate below only adds the transport-specific
# backend + generated sample type.
target_link_libraries(mo_dds PUBLIC malbinary)

if(MO_TRANSPORT_ZMQ)
    target_sources(mo_dds PRIVATE backend_zmq.c)
    target_compile_definitions(mo_dds PUBLIC MO_HAVE_ZMQ)
    target_link_libraries(mo_dds PUBLIC malzmq)
endif()

# Cyclone DDS backend (B-021). Transport-specific pieces only: the backend
# and the generated MoDDS_Payload sample type (needs ddsc). The transport-
# agnostic codec (mo_dds_core.c) is built unconditionally above.
if(MO_TRANSPORT_DDS_CYCLONE)
    target_sources(mo_dds PRIVATE
        backend_cyclone.c
        gen/mo_payload.c
    )
    target_include_directories(mo_dds PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}   # "gen/mo_payload.h"
    )
    target_compile_definitions(mo_dds PUBLIC MO_HAVE_CYCLONE)
    target_link_libraries(mo_dds PUBLIC ddsc)
endif()

# Fast DDS backend (B-031). The sample type is a hand-written TopicDataType
# (no idlc codegen — locked constraint), so there are no generated-type
# sources: only the backend TU. The vendored `fastdds` target brings
# fastcdr/asio/foonathan_memory transitively through its PUBLIC link.
if(MO_TRANSPORT_DDS_FASTDDS)
    target_sources(mo_dds PRIVATE backend_fastdds.cpp)
    target_compile_definitions(mo_dds PUBLIC MO_HAVE_FASTDDS)
    target_link_libraries(mo_dds PUBLIC fastdds)
endif()

# B-051 (REQ-API-01): the pure-C facade library. Slice 1 is the frozen
# contract only (include/momaldds/mo_maldds.h + mo_maldds.c): no transport,
# no backend calls, so the target needs nothing beyond the public include
# dir. Backend wiring and install/export rules land with B-061 (packaging);
# unit tests link this target instead of recompiling the TU (pure logic).
add_library(momaldds STATIC
    mo_maldds.c
)
target_include_directories(momaldds PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
    # B-061: after install the header lives at <prefix>/include/momaldds/
    # (top-level CMakeLists installs it); consumers resolve via the export.
    $<INSTALL_INTERFACE:include>
)
