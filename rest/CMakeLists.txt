# B-052 (REQ-API-02): REST JSON server — the cpp-httplib adapter over the
# tested mo_rest core. Transport-independent (pure facade + policy config
# only), so it builds in EVERY configuration, like the operator tools.
add_executable(mo_rest_server
    mo_rest_main.cpp
    mo_rest_server.cpp
    mo_rest_core.cpp
)

target_include_directories(mo_rest_server PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/third_party/cpp-httplib
    ${CMAKE_SOURCE_DIR}/third_party/cjson
)

# mo_dds: mo_router_load_config — the demo's config discipline, ONE loader so
# server and demo cannot drift (plus the mo_policy types). momaldds: the
# frozen facade (mo_maldds_init/publish/subscribe). Threads + ws2_32 (Windows
# sockets for httplib) propagate from mo_dds PUBLIC; httplib is header-only.
target_link_libraries(mo_rest_server PRIVATE mo_dds momaldds)

# Same baked-default pattern as demo/CMakeLists.txt (absolute source-tree
# path; MO_ROUTER_CONFIG / --policy override — packaged deployments need the
# override, a known caveat shared with the demos).
target_compile_definitions(mo_rest_server PRIVATE
    MO_REST_DEFAULT_CONFIG="${CMAKE_SOURCE_DIR}/config/mo_dds_router.json"
)

install(TARGETS mo_rest_server RUNTIME DESTINATION bin)