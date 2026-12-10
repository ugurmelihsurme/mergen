# Catch2 (vendored)

- Origin: https://github.com/catchorg/Catch2
- Tag: `v2.13.10` (2022-10-16) — **v2 deliberately**: it is a single header
  (`single_include/catch2/catch.hpp`), so no build system is needed and it compiles with
  C++11; v3 requires a multi-header + CMake package and C++14. The repo uses
  `CMAKE_CXX_STANDARD 11`.
- File taken: `single_include/catch2/catch.hpp`
  - sha256: `3725c0f0a75f376a5005dde31ead0feb8f7da7507644c201b814443de8355170`
  - Source: `https://raw.githubusercontent.com/catchorg/Catch2/v2.13.10/single_include/catch2/catch.hpp`
- License: BSL-1.0 (`LICENSE.txt`) → goes into `THIRD_PARTY_NOTICES.md` (B-063).
- Patches: **none**. The file is used as-is; test targets are registered with `add_test`
  in `tests/CMakeLists.txt` (ctest).
- Usage rule: only under `tests/`. Produced libraries (deploy package) do not link
  Catch2 — the test framework is not part of the published interface.