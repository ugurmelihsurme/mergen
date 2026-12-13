# Target
add_library(${LIBRARY_NAME}
  ${SOURCES}
  ${HEADERS_PUBLIC}
  ${HEADERS_PRIVATE}
)

# Alias:
#   - Foo::foo alias of foo
add_library(${PROJECT_NAME}::${LIBRARY_NAME} ALIAS ${LIBRARY_NAME})
message(STATUS "[THAT]:[${CMAKE_CURRENT_LIST_FILE}:${CMAKE_CURRENT_LIST_LINE}] ${PROJECT_NAME}::${LIBRARY_NAME}")
# C++11 — this is the VENDOR floor (the CCSDS MAL libraries), not our own
# standard: MO_CXX_STANDARD in the root CMakeLists.txt sets what mo_dds, the
# tests and the demos are compiled as (14 or 17 by default). Keeping the vendor
# requirement at the minimum is what lets `-DMO_CXX_STANDARD=14` work; raising
# it here would silently force 17 on every consumer.
target_compile_features(${LIBRARY_NAME} PUBLIC cxx_std_11)

# Add definitions for targets
# Values:
#   - Debug  : -DFOO_DEBUG=1
#   - Release: -DFOO_DEBUG=0
#   - others : -DFOO_DEBUG=0
target_compile_definitions(${LIBRARY_NAME} PUBLIC
  "${PROJECT_NAME_UPPERCASE}_DEBUG=$<CONFIG:Debug>")

# Global includes. Used by all targets
# Note:
#   - header can be included by C++ code `#include <foo/foo.h>`
#   - header location in project: ${CMAKE_CURRENT_BINARY_DIR}/generated_headers
target_include_directories(
  ${LIBRARY_NAME} PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>"
    "$<BUILD_INTERFACE:${GENERATED_HEADERS_DIR}>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:.>"
)



# ---------------------------------------------------------------------------
# B-061 (REQ-DEPLOY-01 / DEPLOY.md): the deploy package carries OUR surface
# only — facade header + libmomaldds + moMalDDS config + tools/demos +
# config/ + models/. The MAL libraries are linked statically into our
# binaries and are never consumed as an installed package, so their install
# rules (libs, headers, per-lib configs, exports) are gated behind
# MO_INSTALL_MAL_LIBS (default OFF, declared in the root CMakeLists); ON
# restores the upstream CNES behavior. This file is first-party build glue
# (cmake/, referenced via CMAKE_UTIL_DIR) — the vendor tree's own files stay
# verbatim (VENDOR.md; same layer as the cmake/ shims listed there).
# Note: CMAKE_SKIP_INSTALL_RULES is NOT usable for this — a per-subtree skip
# leaves the parent's include list pointing at unregenerated scripts (measured
# 2026-12-13: mixed scope breaks `cmake --install`, uniform scope kills our
# own rules).
if(MO_INSTALL_MAL_LIBS)

# Targets:
#   - <prefix>/lib/libfoo.a
#   - header location after install: <prefix>/foo/foo.h
#   - headers can be included by C++ code `#include <foo/foo.h>`
message(STATUS "[THAT]:[${CMAKE_CURRENT_LIST_FILE}:${CMAKE_CURRENT_LIST_LINE}]  CMAKE_INSTALL_LIBDIR:${CMAKE_INSTALL_LIBDIR} and CMAKE_INSTALL_INCLUDEDIR:${CMAKE_INSTALL_INCLUDEDIR}")
install(
    TARGETS              "${LIBRARY_NAME}"
    EXPORT               "${TARGETS_EXPORT_NAME}"
    LIBRARY DESTINATION  "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION  "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION  "${CMAKE_INSTALL_BINDIR}"
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

# Headers:
#   - foo/*.h -> <prefix>/include/foo/*.h
install(
    FILES ${HEADERS_PUBLIC}
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${LIBRARY_FOLDER}"
)

# Headers:
#   - generated_headers/foo/version.h -> <prefix>/include/foo/version.h
install(
    #FILES       "${GENERATED_HEADERS_DIR}/${LIBRARY_FOLDER}/version.h"
    FILES       "${GENERATED_HEADERS_DIR}/version.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${LIBRARY_FOLDER}"
)
message(STATUS "[THAT]:[${CMAKE_CURRENT_LIST_FILE}:${CMAKE_CURRENT_LIST_LINE}]  GENERATED_HEADERS_DIR -> ${GENERATED_HEADERS_DIR}")

# Config
#   - <prefix>/lib/cmake/Foo/FooConfig.cmake
#   - <prefix>/lib/cmake/Foo/FooConfigVersion.cmake
install(
    FILES       "${PROJECT_CONFIG_FILE}"
                "${VERSION_CONFIG_FILE}"
    DESTINATION "${CONFIG_INSTALL_DIR}"
)

# Config
#   - <prefix>/lib/cmake/Foo/FooTargets.cmake
install(
  EXPORT      "${TARGETS_EXPORT_NAME}"
  FILE        "${PROJECT_NAME}Targets.cmake"
  DESTINATION "${CONFIG_INSTALL_DIR}"
  NAMESPACE   "${PROJECT_NAME}::"
)

endif() # MO_INSTALL_MAL_LIBS
