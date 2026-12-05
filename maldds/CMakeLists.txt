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

if(MO_TRANSPORT_ZMQ)
    target_sources(mo_dds PRIVATE backend_zmq.c)
    target_compile_definitions(mo_dds PUBLIC MO_HAVE_ZMQ)
    target_link_libraries(mo_dds PUBLIC malzmq)
endif()

# Cyclone DDS backend (B-021). The codec (mo_dds_core) is transport-agnostic
# but lives here because it is the only consumer of the mal binary layer in
# this target; the generated MoDDS_Payload type is committed (gen/README.md).
if(MO_TRANSPORT_DDS_CYCLONE)
    target_sources(mo_dds PRIVATE
        mo_dds_core.c
        backend_cyclone.c
        gen/mo_payload.c
    )
    target_include_directories(mo_dds PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}   # "gen/mo_payload.h"
    )
    target_compile_definitions(mo_dds PUBLIC MO_HAVE_CYCLONE)
    target_link_libraries(mo_dds PUBLIC ddsc malbinary)
endif()
