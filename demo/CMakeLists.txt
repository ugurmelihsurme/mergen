# B-013 demo: CNES pubsub interaction over the mo_backend transport vtable.
# Built only when at least one transport is compiled in.
if(MO_TRANSPORT_ZMQ)
  # Shared demo helpers: CLI map parsing (map_args), orderly actor teardown
  # (app_shutdown) and the lifecycle logging choreography (app_log). Compiled
  # into each executable — both are separate binaries and the helpers are a
  # handful of functions, so a library would only add indirection.
  add_executable(mo_pubsub_demo
      src/mo_pubsub_demo.c
      src/map_args.c
      src/app_shutdown.c
      src/app_log.c
      src/pubsub_app_broker.c
      src/pubsub_app_mypublisher.c
      src/pubsub_app_mysubscriber.c
  )

  target_include_directories(mo_pubsub_demo PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(mo_pubsub_demo PRIVATE
      mo_dds          # brings MO_HAVE_ZMQ + backend registry (B-012)
      malactor        # czmq-based MAL actors (B-013)
      malbinary
      malsplitbinary
      testarea
  )

  # B-014 / REQ-FUNC-02: CNES invoke (request/response) demo.
  add_executable(mo_invoke_demo
      src/mo_invoke_demo.c
      src/map_args.c
      src/app_shutdown.c
      src/app_log.c
      src/invoke_app_myprovider.c
      src/invoke_app_myconsumer.c
  )

  target_include_directories(mo_invoke_demo PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(mo_invoke_demo PRIVATE
      mo_dds
      malactor
      malbinary
      malsplitbinary
      testarea
  )
endif()