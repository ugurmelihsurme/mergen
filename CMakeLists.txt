# Set minimum version of CMake.
cmake_minimum_required(VERSION 3.17)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

# ---------------------------------------------------------------------------
# C++ standard for OUR sources (maldds, tests, demo, Phase-3 API server).
#
# C++17 is the default: it is the oldest standard that provides the things the
# remaining phases actually need — std::optional (policy decisions),
# std::string_view (URI/header parsing without copies), if-init, inline
# variables and std::filesystem (log rotation paths) — and every supported
# toolchain ships it (GCC 8+, MinGW-w64 8+, Clang 7+, MSVC 2019 16.10+).
#
# MO_CXX_STANDARD=14 lowers the floor for an older closed-network MSVC: nothing
# in the tree needs more than C++14, so both values build. 11 is rejected — the
# logging adapter and the Phase-3 REST server assume at least 14.
#
# Scope: the vendored CCSDS MAL tree keeps its own `set(CMAKE_CXX_STANDARD 11)`
# in each subdirectory, so vendor sources are compiled exactly as upstream
# ships them (VENDOR.md). cmake/LibraryConfig.cmake keeps requiring only
# cxx_std_11 for the same reason: it is the vendor floor, not our floor.
# ---------------------------------------------------------------------------
set(MO_CXX_STANDARD 17 CACHE STRING "C++ standard for mo_dds sources (14 or 17)")
set_property(CACHE MO_CXX_STANDARD PROPERTY STRINGS 14 17)
if(NOT MO_CXX_STANDARD MATCHES "^(14|17)$")
  message(FATAL_ERROR
    "MO_CXX_STANDARD='${MO_CXX_STANDARD}' is not supported; use 14 or 17.")
endif()
set(CMAKE_CXX_STANDARD ${MO_CXX_STANDARD})
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MESSAGE_LOG_LEVEL DEBUG)
# Set project name and version
project(ccsdsmo_malc_plusdds)

enable_testing()

# CMake utility directory
set(CMAKE_UTIL_DIR ${PROJECT_SOURCE_DIR}/cmake)

# ctest picks CTestCustom.cmake up from the build-tree root; ship ours so
# vendor-registered tests (e.g. czmq_selftest) are ignored consistently.
configure_file(${CMAKE_UTIL_DIR}/CTestCustom.cmake ${CMAKE_BINARY_DIR}/CTestCustom.cmake COPYONLY)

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
  # Vendor build flags — see third_party/*/UPSTREAM.md and VENDOR.md
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)   # libzmq 4.3.5 declares cmake_minimum_required(2.8.12); CMake 4.x floor
  set(BUILD_SHARED   OFF CACHE BOOL "" FORCE)
  set(ENABLE_DRAFTS  OFF CACHE BOOL "" FORCE)
  set(ENABLE_WS      OFF CACHE BOOL "" FORCE)
  set(BUILD_TESTS    OFF CACHE BOOL "" FORCE)
  set(WITH_DOC       OFF CACHE BOOL "" FORCE)
  set(LIBZMQ_PEDANTIC OFF CACHE BOOL "" FORCE)
  # clang-format convenience targets from libzmq+czmq collide in one tree;
  # shadow the module with a no-op (see cmake/mod-shim/ClangFormat.cmake).
  list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_UTIL_DIR}/mod-shim")
  add_subdirectory(third_party/libzmq EXCLUDE_FROM_ALL)

  # czmq 3.0.2 — CNES malzmq/maltcp require the czmq 3.x API (zctx/zsocket/
  # zloop/zpoller/zhash/zmsg); czmq 4.x removed it, and 3.0.8 release assets
  # are gone from GitHub, so we vendor the v3.0.2 tag (API-compatible patch).
  # Its bundled FindZeroMQ.cmake is pkg-config based; short-circuit its
  # find_path/find_library cache with the in-tree vendored target (no vendor
  # file is edited).
  set(ZEROMQ_INCLUDE_DIRS
      ${libzmq_SOURCE_DIR}/include
      ${libzmq_BINARY_DIR}
      CACHE PATH "in-tree vendored libzmq (short-circuits czmq FindZeroMQ)" FORCE)
  set(ZEROMQ_LIBRARIES libzmq-static CACHE STRING "in-tree vendored libzmq target" FORCE)

  add_subdirectory(third_party/czmq EXCLUDE_FROM_ALL)

  # Include dirs for consumers of vendored zmq/czmq (their CMake sets includes
  # directory-wide, not via target INTERFACE). czmq paths first: both projects
  # generate a platform.h and czmq.h must resolve to czmq's own copy.
  set(MO_ZMQ_INCLUDE_DIRS
      ${CMAKE_SOURCE_DIR}/third_party/czmq/include
      ${czmq_BINARY_DIR}
      ${CMAKE_SOURCE_DIR}/third_party/libzmq/include
      ${libzmq_BINARY_DIR}
      CACHE INTERNAL "vendored zmq/czmq include dirs")

  add_subdirectory(ccsdsmo_malc_plusdds/malzmq)
  # malactor: czmq 3.x zactor wrapper for MAL endpoints (needed by B-013 demo)
  add_subdirectory(ccsdsmo_malc_plusdds/malactor)
endif()

if(MO_TRANSPORT_MALTCP)
  add_subdirectory(ccsdsmo_malc_plusdds/maltcp)
endif()

# ---------------------------------------------------------------------------
# Cyclone DDS backend vendor tree (B-020). third_party/cyclonedds/UPSTREAM.md
# Opt-in: with the option OFF nothing changes for the existing zmq/no-zmq
# build matrix (the subdirectory is not even added).
#
# Only the C core is wanted. These are DIRECTORY-SCOPED normal variables, so
# CMP0077 (vendor sets cmake_minimum_required(3.16) → NEW) makes Cyclone's
# option() calls honour them without poisoning our cache: our own ctest set
# and configure stay untouched.
# ---------------------------------------------------------------------------
if(MO_TRANSPORT_DDS_CYCLONE)
  set(BUILD_IDLC      OFF)   # no IDL compiler → no Java/codegen in an air-gapped tree
  set(BUILD_DDSPERF   OFF)   # we link the library, not its benchmark tool
  set(BUILD_TESTING   OFF)   # vendor tests must not join our ctest set
  set(BUILD_EXAMPLES  OFF)
  set(BUILD_DOCS      OFF)   # also drops the Sphinx requirement
  set(ENABLE_SECURITY OFF)   # identity/crypto layer out of scope
  set(ENABLE_LTO      OFF)   # deterministic, faster link
  set(WERROR          OFF)   # our warning policy does not apply to vendor code
  # Packaging is ours (B-061): keep Cyclone's install() rules out of the tree.
  # Otherwise `cmake --install` would scatter dds headers/configs into the
  # deploy prefix without anyone deciding to ship them.
  set(CMAKE_SKIP_INSTALL_RULES ON)
  add_subdirectory(third_party/cyclonedds)
endif()

# Generated CCSDS test types used by the demo (B-013). Transport-agnostic —
# links only mal/malbinary/malsplitbinary — so the demo builds for either
# transport; the cyclone tree uses the pthread actor shim instead of the
# czmq-based malactor (B-023).
if(MO_TRANSPORT_ZMQ OR MO_TRANSPORT_DDS_CYCLONE)
  add_subdirectory(ccsdsmo_malc_plusdds/test/testarea)
endif()

# mo_dds core: backend vtable + registry (B-012). Must come after transports.
add_subdirectory(maldds)

# Operator tools (B-041+): transport-independent, built always.
add_subdirectory(tools)

if(MO_BUILD_TESTS)
  # B-013 pubsub demo (needs a transport; see demo/CMakeLists.txt)
  add_subdirectory(demo)
  # Unit tests: pure logic, transport-independent (Catch2, vendored).
  add_subdirectory(tests)
endif()

# Library examples
add_subdirectory(testapp)

