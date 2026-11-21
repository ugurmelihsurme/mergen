# Set minimum version of CMake.
cmake_minimum_required(VERSION 3.17)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MESSAGE_LOG_LEVEL DEBUG)
# Set project name and version
project(ccsdsmo_malc_plusdds)

enable_testing()

# CMake utility directory
set(CMAKE_UTIL_DIR ${PROJECT_SOURCE_DIR}/cmake)

# ---------------------------------------------------------------------------
# Transport / feature options (B-005, see BACKLOG.md).
# Transports are additive; every backend implements the mo_backend_ops vtable
# (ARCHITECTURE.md). Default set is tuned for the air-gapped static deploy.
# ---------------------------------------------------------------------------
option(MO_BUILD_TESTS      "Build CCSDS MO test applications"          ON)
option(MO_TRANSPORT_ZMQ    "Build ZMQ transport (vendor libzmq)"       OFF)
option(MO_TRANSPORT_MALTCP "Build TCP transport (needs pthread)"       OFF)
option(MO_TRANSPORT_DDS_CYCLONE "Cyclone DDS backend (Phase 2a)"       OFF)
option(MO_TRANSPORT_DDS_FASTDDS "Fast DDS backend (Phase 2b)"          OFF)

if(MO_TRANSPORT_MALTCP AND WIN32)
  message(WARNING "MO_TRANSPORT_MALTCP is not supported on Windows (pthread); disabling.")
  set(MO_TRANSPORT_MALTCP OFF)
endif()

# Library sources
add_subdirectory(ccsdsmo_malc_plusdds)

if(MO_TRANSPORT_ZMQ)
  add_subdirectory(third_party/libzmq EXCLUDE_FROM_ALL)
  add_subdirectory(ccsdsmo_malc_plusdds/malzmq)
endif()

if(MO_TRANSPORT_MALTCP)
  add_subdirectory(ccsdsmo_malc_plusdds/maltcp)
endif()

# Library examples
add_subdirectory(testapp)

