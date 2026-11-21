# mo_dds_app core: backend vtable + registry (+ Phase-2 router/policy here).
# Static, header-only today; becomes libmomaldds in Phase 3 (B-051/B-061).
add_library(mo_dds STATIC
    backend_registry.c
    mo_service_map.c
)

target_include_directories(mo_dds PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
)

target_link_libraries(mo_dds PUBLIC mal)

if(MO_TRANSPORT_ZMQ)
    target_sources(mo_dds PRIVATE backend_zmq.c)
    target_compile_definitions(mo_dds PUBLIC MO_HAVE_ZMQ)
    target_link_libraries(mo_dds PUBLIC malzmq)
endif()
