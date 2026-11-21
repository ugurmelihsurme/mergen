project(malactor VERSION 1.0.1 DESCRIPTION "malactor description")

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(${CMAKE_UTIL_DIR}/SimpleFindPackage.cmake)

# In-tree friendly: skip install-prefix lookup when built from the superbuild (B-013).
if(NOT TARGET mal)
set(mal_ROOT  "${CMAKE_INSTALL_PREFIX}")
simpleFind(mal
    mal_ctx.h
    mal_endpoint.h
    mal_poller.h
    mal_routing.h
)
endif()

# Set environment variables
include(${CMAKE_UTIL_DIR}/SetEnv.cmake)

set(SOURCES
  src/mal_actor.c
  src/malactor.c
)

set(HEADERS_PUBLIC
 include/mal_actor.h
 include/malactor.h
 include/malactor_library.h
)

include(${CMAKE_UTIL_DIR}/LibraryConfig.cmake)

# czmq 3.x zactor; vendored static target (third_party/, see VENDOR.md).
# $<BUILD_INTERFACE> wrap keeps it out of the installed export set (B-061).
target_link_libraries(malactor PUBLIC
                       mal
                       "$<BUILD_INTERFACE:czmq>"
)

if(NOT TARGET mal)
target_include_directories(malactor PUBLIC
                          "${mal_INCLUDE_DIR}"
)
endif()

# czmq exposes its includes directory-wide, not via target INTERFACE.
# BUILD_INTERFACE per entry (see malzmq/CMakeLists.txt, same pattern).
if(DEFINED MO_ZMQ_INCLUDE_DIRS)
set(_mo_zmq_iface)
foreach(_mo_zmq_dir IN LISTS MO_ZMQ_INCLUDE_DIRS)
    list(APPEND _mo_zmq_iface "$<BUILD_INTERFACE:${_mo_zmq_dir}>")
endforeach()
target_include_directories(malactor PUBLIC ${_mo_zmq_iface})
unset(_mo_zmq_iface)
endif()