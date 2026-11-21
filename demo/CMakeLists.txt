# B-013 demo: CNES pubsub interaction over the mo_backend transport vtable.
# Built only when at least one transport is compiled in.
if(MO_TRANSPORT_ZMQ)
  add_executable(mo_pubsub_demo
      src/mo_pubsub_demo.c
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
endif()