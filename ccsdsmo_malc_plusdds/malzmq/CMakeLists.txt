project(malzmq VERSION 1.0.1 DESCRIPTION "malzmq description")

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(${CMAKE_UTIL_DIR}/SimpleFindPackage.cmake)

# In-tree friendly: skip install-prefix lookup when built from the superbuild (B-011).
if(NOT TARGET malbinary)
set(malbinary_ROOT  "${CMAKE_INSTALL_PREFIX}")
simpleFind(malbinary
    malbinary_decoder.h
    malbinary_encoder.h
    malbinary.h
)
endif()

# Set environment variables
include(${CMAKE_UTIL_DIR}/SetEnv.cmake)

set(SOURCES
  src/malzmq.c
  src/malzmq_ctx.c
  src/malzmq_header.c
)

set(HEADERS_PUBLIC
 include/malzmq.h
 include/malzmq_ctx.h
 include/malzmq_header.h
 include/malzmq_library.h
)

include(${CMAKE_UTIL_DIR}/LibraryConfig.cmake)

# Vendored zmq/czmq static targets (third_party/, see VENDOR.md).
# $<BUILD_INTERFACE> wrap: these in-tree targets are intentionally NOT baked
# into the installed export set (B-061 provides them via the deploy package).
target_link_libraries(malzmq PUBLIC
                       malbinary
                       "$<BUILD_INTERFACE:czmq>"
                       "$<BUILD_INTERFACE:libzmq-static>"
)

if(NOT TARGET malbinary)
target_include_directories(malzmq PUBLIC
                          "${malbinary_INCLUDE_DIR}"
)
endif()

# czmq/libzmq expose their includes directory-wide, not via target INTERFACE.
# BUILD_INTERFACE per entry (a multi-item list inside one genex would be split
# on ';' and corrupted); keeps vendored source paths out of the export set.
if(DEFINED MO_ZMQ_INCLUDE_DIRS)
set(_mo_zmq_iface)
foreach(_mo_zmq_dir IN LISTS MO_ZMQ_INCLUDE_DIRS)
    list(APPEND _mo_zmq_iface "$<BUILD_INTERFACE:${_mo_zmq_dir}>")
endforeach()
target_include_directories(malzmq PUBLIC ${_mo_zmq_iface})
unset(_mo_zmq_iface)
endif()