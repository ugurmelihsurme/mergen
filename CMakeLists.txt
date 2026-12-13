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

# ---------------------------------------------------------------------------
# Fast DDS backend vendor tree (B-030). Third-party: eProsima Fast DDS 3.6.3
# (Apache-2.0) + Fast-CDR 2.3.8 (LGPL-2.1-only w/ AutoSell exception) — see
# third_party/fastdds/UPSTREAM.md + third_party/foonathan_memory/UPSTREAM.md.
# Opt-in, default OFF; with the option OFF neither subtree is added (same
# pattern as Cyclone above, B-020).
#
# Heaviest vendor so far (~5.7k files). The v3.6.3 tag archive ships NO git
# submodule content, so the three pins were expanded as commit archives under
# third_party/fastdds/thirdparty/: fastcdr (6dc3f35), asio (ed6aa8a),
# tinyxml2 (8c8293b) — byte-faithful to `git submodule update`, air-gap safe.
# THIRDPARTY=ON makes the vendor macros prefer those in-tree copies and
# THIRDPARTY_UPDATE=OFF guarantees they never `git` anything; THIRDPARTY_<pkg>=FORCE
# additionally short-circuits the "system package" find (VENDOR.md rule 2:
# system packages are never linked).
#
# foonathan_memory is NOT a fastdds submodule: fastdds calls a bare
# `find_package(foonathan_memory REQUIRED)` (third_party/fastdds/
# CMakeLists.txt:262), which upstream satisfies via the `foonathan_memory_vendor`
# wrapper that git-clones at configure time — an air-gap violation. Instead the
# library is vendored separately (third_party/foonathan_memory/, Zlib), added
# here BEFORE Fast DDS configures, and surfaced to the vendor's find_package
# through the first-party no-op config shim cmake/shim/foonathan_memory/.
#
# Same CMP0077 NEW discipline as Cyclone: directory-scoped normal variables
# that the vendor's option() calls honour (vendor cmake_minimum_required is
# 3.22 ≥ 3.13). The vendor macros still create a few THIRDPARTY* cache
# entries — upstream behaviour — but every read sees our values first.
# ---------------------------------------------------------------------------
if(MO_TRANSPORT_DDS_FASTDDS)
  set(THIRDPARTY           ON)    # use in-tree thirdparty/{fastcdr,asio,tinyxml2}
  set(THIRDPARTY_UPDATE    OFF)   # never `git submodule update` (air-gap; vendored)
  set(THIRDPARTY_fastcdr   FORCE) # never fall back to a system fastcdr
  set(THIRDPARTY_Asio      FORCE) # ditto asio (FindAsio points at vendored headers)
  set(THIRDPARTY_TinyXML2  FORCE) # ditto tinyxml2 (FindTinyXML2 builds vendored source)
  set(BUILD_SHARED_LIBS    OFF)   # locked static deploy → FASTDDS_STATIC auto-ON
  set(SECURITY             OFF)   # identity/crypto layer out of scope (B-031 decision)
  set(NO_TLS               ON)    # never link system OpenSSL (air-gap)
  set(SQLITE3_SUPPORT      OFF)   # persistence out of scope; no system sqlite3
  set(EPROSIMA_BUILD       OFF)   # vendor default: no tools/examples/tests sweep
  set(COMPILE_TOOLS        OFF)   # fds/fastdds CLI tools are not part of the library deploy
  set(BUILD_TESTING        OFF)   # vendor tests must not join our ctest set
  set(FOONATHAN_MEMORY_BUILD_TOOLS OFF) # the memory library only, not its tools
  # Packaging is ours (B-061): keep both vendors' install()/export rules out.
  set(CMAKE_SKIP_INSTALL_RULES ON)
  add_subdirectory(third_party/foonathan_memory)
  # Point the vendor's bare find_package(foonathan_memory REQUIRED) at the
  # first-party shim (config mode) instead of any installed system package.
  set(foonathan_memory_DIR "${CMAKE_SOURCE_DIR}/cmake/shim/foonathan_memory")
  add_subdirectory(third_party/fastdds)
endif()

# Generated CCSDS test types used by the demo (B-013). Transport-agnostic —
# links only mal/malbinary/malsplitbinary — so the demo builds for either
# transport; the cyclone tree uses the pthread actor shim instead of the
# czmq-based malactor (B-023).
if(MO_TRANSPORT_ZMQ OR MO_TRANSPORT_DDS_CYCLONE OR MO_TRANSPORT_DDS_FASTDDS)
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

