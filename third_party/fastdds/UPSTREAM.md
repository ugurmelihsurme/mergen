# Fast DDS (+ expanded submodule pins) — vendored source

| | |
|---|---|
| Main origin | https://github.com/eProsima/Fast-DDS |
| Tag | `v3.6.3` (release published 2026-11-25; current 3.x line, patch release) |
| Source taken from | `https://github.com/eProsima/Fast-DDS/archive/refs/tags/v3.6.3.tar.gz` |
| sha256 (archive) | `5e1b8b97738efc6df712356409df073aa1a13385d38a62b57af1953b8082650f` |
| Archive size | 8,312,288 B |
| Retrieved | 2026-12-12 (network download approved by the user, see PLAN.md "Blockers and replanning") |
| License | Apache-2.0 (`LICENSE` kept) → `THIRD_PARTY_NOTICES.md` (B-063) |
| Backlog | [B-030](../../BACKLOG.md#b-030) |

## Why v3.6.3
The two maintained lines at approval time were 2.14.x and 3.6.x (both published patch
releases within days of each other, 2026-11-25/26). v3.6.3 is the current line's patch
release; its dependency graph is identical to 2.14.8's (fastcdr 2, asio, tinyxml2,
foonathan_memory), so the older line offered no structural advantage. CMake floor 3.22
(≥ CMake 4 compatibility floor), no Java/idlc/codegen for the core library, static build
supported (`FASTDDS_STATIC` auto-set when `BUILD_SHARED_LIBS=OFF`).

## Expanded submodule pins (inside `thirdparty/`)
The tag archive does **not** carry submodule content. The pins the v3.6.3 gitlink tree
references were expanded **as commit archives** (byte-faithful to what `git submodule
update` would check out), so the in-tree build never needs git/network:

| Path | Origin | Pin | Tag equivalence | Archive sha256 | License |
|---|---|---|---|---|---|
| `thirdparty/fastcdr/` | https://github.com/eProsima/Fast-CDR | `6dc3f359e59be8efa74921e876272f3997f1ce75` | **= tag `v2.3.8`** ("Bump version to 2.3.8", 2026-11-19) | `408620ee49c76350b1c5808698fb5925b9d4bb97e7bf26eca3bb3e12bd7b7bde` (3,133,204 B) | Apache-2.0 |
| `thirdparty/asio/` | https://github.com/chriskohlhoff/asio | `ed6aa8a13d51dfc6c00ae453fc9fb7df5d6ea963` | **= annotated tag `asio-1-34-2`** (derefs to the same commit; "asio version 1.34.2 released", 2025-04-10) | `9d4619e1ea963d3c72c8dc07d5d8c9c4fab67141990b4f8cb10e5d8ad2c83f42` (2,851,316 B) | BSL-1.0 (`asio/LICENSE_1_0.txt`, `asio/COPYING`) |
| `thirdparty/tinyxml2/` | https://github.com/leethomason/tinyxml2 | `8c8293ba8969a46947606a93ff0cb5a083aab47a` | **= tag `6.0.0`** ("setting the version to 6.0.0", 2017-12-11) | `17995f6508c54c296f07c8fa661cc3f25927a2b0855cf9b0d50b8c6993a63acb` (576,730 B) | zlib — the tree carries **no** LICENSE file; the license text is in the header of every source file (stated in `readme.md`) |

`thirdparty/android-ifaddrs/` and `thirdparty/dds-types-test/` are ANDROID-only /
test-only gitlinks; they stay empty (git cannot track empty directories — harmless:
`android-ifaddrs` is referenced only under `if(ANDROID)`, `dds-types-test` only from
test targets whose options default OFF).

Committed (non-submodule) `thirdparty/` content that ships inside the archive:
`boost/` (header subset for the SHM transport, probed by `FindThirdpartyBoost.cmake`
via try_compile — **not** system Boost), `nlohmann-json/`, `filewatch/`,
`optionparser/` (unconditional `add_subdirectory`), `taocpp-pegtl/`.

## Patches applied
**None.** No vendor file was edited (VENDOR.md rule 5). Removed from the snapshot:
`.gitignore` / `.gitmodules` files only (git metadata, not source — rule 8b precedent
from czmq/cyclone). Everything else is as-is, **including** `examples/` (behind
`COMPILE_EXAMPLES`, default OFF), `fuzz/` (behind the `LIB_FUZZING_ENGINE` env var) and
`test/` (unconditional `add_subdirectory(test)`; its heavy data dirs are only consumed
by test targets whose options default OFF). Snapshot size kept as-is on purpose
(~103 MB / ~5.6k files): the first landing is zero-configure-risk; pruning verified-
unreferenced paths (asio `src/`, `test/dds-types-test/`) is a possible follow-up item,
not done here.

Line endings: tinyxml2 ships a CRLF working copy and its **own** `.gitattributes`
(`* text=auto`); git therefore stores 6 of its files LF-normalized in the index while
the worktree stays byte-identical to the 6.0.0 archive. The deeper `.gitattributes`
wins over any root-level rule (verified empirically), and vendor files are not to be
patched (VENDOR.md rule 5), so this is left as-is — C/C++ compilation is line-ending
agnostic. `check_vendor_complete.sh` compares paths, not bytes: green either way.

## How it is built in this project
Root `CMakeLists.txt` when `MO_TRANSPORT_DDS_FASTDDS=ON` (default **OFF**) — directory-
scoped variables only (CMP0077 NEW, Cyclone precedent):

```cmake
set(THIRDPARTY ON)             # use in-tree thirdparty/{fastcdr,asio,tinyxml2}
set(THIRDPARTY_UPDATE OFF)     # never run `git submodule update` (air-gap)
set(THIRDPARTY_fastcdr ON FORCE)   # vendor's cmake/modules/*: plain set() must
set(THIRDPARTY_Asio ON FORCE)      # not clobber our choices (CMP0077 OFF era)
set(THIRDPARTY_TinyXML2 ON FORCE)
set(BUILD_SHARED_LIBS OFF)     # static deploy (locked decision)
set(SECURITY OFF)              # identity/crypto out of scope (air-gap)
set(NO_TLS ON)                 # never link system OpenSSL
set(SQLITE3_SUPPORT OFF)       # persistence out of scope; no system sqlite3
set(EPROSIMA_BUILD OFF)        # default; keeps vendor tests/examples off
set(COMPILE_TOOLS OFF)         # ON by default on Linux (fastdds CMakeLists.txt:418)
set(BUILD_TESTING OFF)         # vendor test/ is add_subdirectory'd unconditionally
set(FOONATHAN_MEMORY_BUILD_TOOLS OFF)
set(CMAKE_SKIP_INSTALL_RULES ON)  # packaging is ours (B-061)
add_subdirectory(third_party/foonathan_memory)
set(foonathan_memory_DIR "${CMAKE_SOURCE_DIR}/cmake/shim/foonathan_memory")
add_subdirectory(third_party/fastdds)   # no EXCLUDE_FROM_ALL: its libs are the
                                        # deliverable, not a build-time detail
```

`foonathan_memory` is **not** a submodule: Fast DDS calls a bare
`find_package(foonathan_memory REQUIRED)`. It is vendored separately at
`third_party/foonathan_memory/` (see its own `UPSTREAM.md`) and surfaced through the
first-party shim `cmake/shim/foonathan_memory/foonathan_memory-config.cmake`
(VENDOR.md rule 5 precedent: `cmake/mod-shim/ClangFormat.cmake`). The eProsima wrapper
`foonathan_memory_vendor` was deliberately **not** used: it git-clones the library at
configure time, breaking the air-gap contract.

Integration points verified against the v3.6.3 sources:
- `eprosima_find_package(fastcdr 2 REQUIRED)` → `add_subdirectory(thirdparty/fastcdr)`
  when `thirdparty/fastcdr/CMakeLists.txt` exists (it does — expanded above);
  Fast-CDR forces `BUILD_TESTING=OFF` itself, builds only `src/cpp`.
- `eprosima_find_thirdparty(Asio asio VERSION 1.13.0)` → `FindAsio.cmake` locates
  `asio.hpp` under the prepended prefix `thirdparty/asio` (`asio/include/asio.hpp`);
  header-only, nothing compiled. Pinned 1.34.2 ≥ required 1.13.0.
- `eprosima_find_thirdparty(TinyXML2 tinyxml2)` → `FindTinyXML2.cmake` with
  `THIRDPARTY_TinyXML2=ON` compiles **from source**: `find_path` for `tinyxml2.h` /
  `tinyxml2.cpp`; the vendor's own 2.6-era CMakeLists is never used.
- `find_package(ThirdpartyBoost REQUIRED)` → try_compile probe of the committed
  `thirdparty/boost/include` subset; on failure it only disables the SHM transport
  (no system Boost is ever linked).
