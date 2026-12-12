# foonathan/memory — vendored source

| | |
|---|---|
| Origin | https://github.com/foonathan/memory |
| Tag | `v0.7-4` |
| Source taken from | `https://github.com/foonathan/memory/archive/refs/tags/v0.7-4.tar.gz` |
| sha256 (archive) | `e6b532c78022709dcf8ae3db9cad0d687df12ec67141f688a01a1abd82ed2810` |
| Archive size | 190,155 B |
| Retrieved | 2026-12-12 (network download approved by the user, see PLAN.md "Blockers and replanning") |
| License | Zlib-style (`LICENSE` kept: "Copyright (C) 2015-2025 Jonathan Müller and foonathan/memory contributors", provided 'as-is') → `THIRD_PARTY_NOTICES.md` (B-063) |
| Backlog | [B-030](../../BACKLOG.md#b-030) |

## Why vendored separately (not via foonathan_memory_vendor)
Fast DDS does **not** take foonathan/memory as a submodule; it calls a bare
`find_package(foonathan_memory REQUIRED)` (`src/cpp/CMakeLists.txt` links the
`foonathan_memory` target into `fastrtps`/`fastdds` whenever
`HAS_MEMORY_POOL`/`NO_STORAGE` is off). The upstream convenience wrapper
`eProsima/foonathan_memory_vendor` **git-clones the library at configure time**,
which breaks the air-gap contract (AGENTS.md: no network during build). The library
itself therefore lives here as a plain vendored tree.

Upstream pins it recommends: Fast DDS 3.x wants the modern line; `v0.7-4` (2025) is the
current stable release. CMake floor 3.14 ≥ the project's floor.

## Patches applied
**None.** No vendor file was edited (VENDOR.md rule 5). Removed from the snapshot:
`.gitignore` only (git metadata, not source). Everything else as-is: `include/`,
`src/`, `cmake/`, `doc/`, `example/`, `test/`, `tool/` all kept (examples/tests/tools
are behind `FOONATHAN_MEMORY_BUILD_EXAMPLES`/`_TESTS`/`_TOOLS`, default OFF — verified
in `cmake/configuration.cmake`).

## How it is built in this project
The vendor tree ships its own top-level `CMakeLists.txt` (`project(FOONATHAN_MEMORY)`,
target `foonathan_memory`, installs an export set). Two integration facts shape the
wiring in the root `CMakeLists.txt` (`MO_TRANSPORT_DDS_FASTDDS=ON` path):

1. `add_subdirectory(third_party/foonathan_memory)` is directory-scoped **before**
   `add_subdirectory(third_party/fastdds)`, so the in-tree target `foonathan_memory`
   exists when Fast DDS configures.
2. Fast DDS's `find_package(foonathan_memory REQUIRED)` must succeed. The first-party
   shim `cmake/shim/foonathan_memory/foonathan_memory-config.cmake` (on
   `CMAKE_PREFIX_PATH`, VENDOR.md rule 5 precedent: `cmake/mod-shim/ClangFormat.cmake`)
   makes that call a no-op when the target is already defined — the target comes from
   the subdirectory, not from any installed system package. Nothing is installed;
   `CMAKE_SKIP_INSTALL_RULES ON` stays in effect for the whole subtree.

Version note: the vendor tree's own CMake hardcodes
`FOONATHAN_MEMORY_VERSION_MAJOR/MINOR/PATCH = 0/7/4` as cache strings — consistent
with the `v0.7-4` tag; nothing to reconcile.
