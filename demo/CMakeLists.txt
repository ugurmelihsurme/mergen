# B-013/B-014 demos: CNES pubsub + invoke interaction over the mo_backend
# transport vtable. Built when at least one transport is compiled in; the
# actor runtime differs per tree (B-023):
#   - zmq tree:      vendored malactor (czmq zactor)
#   - cyclone/fastdds trees:  demo/pthread_actor shim (same mal_actor API,
#     no czmq)
if(MO_TRANSPORT_ZMQ OR MO_TRANSPORT_DDS_CYCLONE OR MO_TRANSPORT_DDS_FASTDDS)
  # Shared demo helpers: CLI map parsing (map_args), orderly actor teardown
  # (app_shutdown), the lifecycle logging choreography (app_log) and the
  # router reporting glue (app_router, B-042). Compiled into each executable —
  # both are separate binaries and the helpers are a handful of functions, so
  # a library would only add indirection.
  add_executable(mo_pubsub_demo
      src/mo_pubsub_demo.c
      src/map_args.c
      src/app_router.c
      src/app_shutdown.c
      src/app_log.c
      src/pubsub_app_broker.c
      src/pubsub_app_mypublisher.c
      src/pubsub_app_mysubscriber.c
  )

  # B-014 / REQ-FUNC-02: CNES invoke (request/response) demo.
  add_executable(mo_invoke_demo
      src/mo_invoke_demo.c
      src/map_args.c
      src/app_router.c
      src/app_shutdown.c
      src/app_log.c
      src/invoke_app_myprovider.c
      src/invoke_app_myconsumer.c
  )

  if(MO_TRANSPORT_ZMQ)
    set(MO_DEMO_ACTOR_LIB malactor) # czmq-based MAL actors (B-013)
  else()
    # Cyclone/FastDDS trees have no czmq: compile the pthread actor shim instead. Its
    # include/ directory carries the API-compatible mal_actor.h (+ the
    # zclock_sleep macro the ported CNES sources call) and must precede
    # demo/include so "mal_actor.h" resolves to the shim.
    add_library(mo_demo_actor_pthread STATIC
        pthread_actor/src/mo_actor_pthread.c
    )
    target_include_directories(mo_demo_actor_pthread PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/pthread_actor/include
    )
    target_link_libraries(mo_demo_actor_pthread PUBLIC mo_dds)
    set(MO_DEMO_ACTOR_LIB mo_demo_actor_pthread)
  endif()

  foreach(demo mo_pubsub_demo mo_invoke_demo)
    target_include_directories(${demo} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    # B-061 packaging (REQ-DEPLOY-01): the demos are the runnable proof in
    # the deploy tree's bin/ (DEPLOY.md: "bin/ demo exes").
    install(TARGETS ${demo} RUNTIME DESTINATION bin)
    # B-042: absolute default router-config path so the demos find the policy
    # file from any working directory (MO_ROUTER_CONFIG env still overrides).
    target_compile_definitions(${demo} PRIVATE
        MO_ROUTER_DEFAULT_CONFIG="${CMAKE_SOURCE_DIR}/config/mo_dds_router.json"
    )
    target_link_libraries(${demo} PRIVATE
        mo_dds          # brings the backend registry (B-012) + mal/malbinary
        ${MO_DEMO_ACTOR_LIB}
        malbinary
        malsplitbinary
        testarea
    )
  endforeach()
endif()