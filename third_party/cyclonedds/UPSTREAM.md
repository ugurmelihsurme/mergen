# Eclipse Cyclone DDS — vendored source

| | |
|---|---|
| Origin | https://github.com/eclipse-cyclonedds/cyclonedds |
| Tag | `0.10.5` (last release of the 0.10 line; 11.x deliberately **not chosen** — we do not want behavior/capability surprises on a closed-network target) |
| Source taken from | `https://github.com/eclipse-cyclonedds/cyclonedds/archive/refs/tags/0.10.5.tar.gz` (the release has **no asset**, the tag archive was used — same situation as czmq 3.0.2) |
| sha256 (archive) | `ec3ec898c52b02f939a969cd1a276e219420e5e8419b21cea276db35b4821848` |
| Archive size | 6,982,715 B |
| Retrieved | 2026-11-22 |
| License | EPL-2.0 OR BSD-3-Clause (`LICENSE`, `NOTICE.md` kept) → `THIRD_PARTY_NOTICES.md` (B-063) |
| Backlog | [B-020](../../BACKLOG.md#b-020) |

## Patches applied
**None.** No vendor file was edited (VENDOR.md rule 5). Integration is done through
directory-scoped variables inside the root `CMakeLists.txt` (below).

## Paths pruned from the tree
The archive content was copied **as-is**; only paths that do not affect the build and are
never referenced conditionally/unconditionally by CMake were not taken
(15 MB / 1033 files):

| Path | Why |
|---|---|
| `docs/dev`, `docs/manual` (5.5 MB) | `docs/CMakeLists.txt` was **kept** (unconditional `add_subdirectory(docs)` requires it); the content needs only `BUILD_DOCS=ON` + Sphinx — not installed in the closed network |
| `examples/` | behind `if(BUILD_EXAMPLES)` (default OFF) |
| `fuzz/` | only added when the `LIB_FUZZING_ENGINE` environment variable is defined |
| `.azure/`, `azure-pipelines.yml`, `.codecov.yml`, `WiX/`, `.gitignore`, `.gitmodules` | CI/packaging tooling; CMake reference verified (none). `.gitmodules` is empty — no submodules, no missing-content risk |

## How it is built in this project
The root `CMakeLists.txt` when `MO_TRANSPORT_DDS_CYCLONE=ON` (default **OFF**):

```cmake
set(BUILD_IDLC OFF)        # no IDL compiler used → no Java/codegen dependency
set(BUILD_DDSPERF OFF)     # not the measurement tool, we want the library
set(BUILD_TESTING OFF)     # our ctest set runs, not vendor tests
set(ENABLE_SECURITY OFF)   # identity/crypto layer out of scope (air-gap, unnecessary dependency)
set(ENABLE_LTO OFF)        # deterministic + fast link
set(WERROR OFF)            # our compiler warning policy does not transfer to vendor code
set(CMAKE_SKIP_INSTALL_RULES ON)  # the packaging decision is ours (B-061)
add_subdirectory(third_party/cyclonedds)
```

Thanks to `CMP0077` (CMake ≥3.13, NEW with the vendor's own `cmake_minimum_required(VERSION 3.16)`)
these are **directory-scoped normal variables**: they do not poison CACHE and do not touch
our `BUILD_TESTING`/ctest behavior.

## Verified baseline (2026-11-22, GCC 16 / CMake 4.x, Linux x86-64, static Release)
- Isolated raw tree: configure rc=0, build rc=0, **0 `error:`**, 2 warnings; `libddsc.a` 2.2 MB
- `nm libddsc.a` → `T dds_create_participant` (the C API is really defined)
- Build duration: ~60 s (`-j$(nproc)`)

## Usage decision (binding for B-021)
**`idlc` will not be used.** The DDS Topic will be a hand-declared opaque `octet sequence`;
the MAL header+body already has its own binary encoding (malbinary/malsplitbinary), and DDS-XTypes
code generation would mean a second serialization layer in this architecture. This keeps the Java
and codegen dependency out of the repo (air-gap rule).