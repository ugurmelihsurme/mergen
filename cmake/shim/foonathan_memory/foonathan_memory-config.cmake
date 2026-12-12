# foonathan_memory-config.cmake — first-party package-config shim (B-030).
#
# Why this file exists: Fast DDS 3.6.3 calls a bare `find_package(foonathan_memory
# REQUIRED)` (third_party/fastdds/CMakeLists.txt:262). Upstream eProsima surfaces
# the dependency through the `foonathan_memory_vendor` wrapper, which git-clones
# the library at configure time — an air-gap violation (VENDOR.md: the build
# never sees the internet). Instead mo_dds_app vendors the library separately
# (third_party/foonathan_memory/, Zlib) and add_subdirectory()s it BEFORE Fast
# DDS configures, so the `foonathan_memory` target already exists when the
# vendor's find_package runs.
#
# The root CMakeLists points the normal variable `foonathan_memory_DIR` at this
# directory, so the vendor's find_package resolves here (config mode) instead
# of an installed system package (VENDOR.md rule 2: system packages are never
# linked).
#
# .gitignore note: the root `*-config.cmake` pattern would swallow this file —
# the negation rule (!cmake/shim/**) keeps it tracked as first-party source.

if(TARGET foonathan_memory)
  set(foonathan_memory_FOUND TRUE)
  return()
endif()

message(FATAL_ERROR
  "foonathan_memory shim: target `foonathan_memory` does not exist — "
  "the root CMakeLists must add_subdirectory(third_party/foonathan_memory) "
  "BEFORE add_subdirectory(third_party/fastdds) (B-030).")