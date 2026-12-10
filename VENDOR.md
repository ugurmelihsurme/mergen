# VENDOR — 3rd-party dependency inventory

> Parent doc: [PLAN.md](PLAN.md) · Rule: the build never sees the internet; every source ships with its own LICENSE. The license summary is compiled into `THIRD_PARTY_NOTICES.md` in the deploy package (B-063).

| Source | Version | License | Purpose | Status / note |
|---|---|---|---|---|
| CNES libccsdsmo (mal, malattributes, malutil(clog), malbinary, malsplitbinary, malzmq, maltcp, malactor) | 2016 snapshot | MIT | CCSDS MO core | ✅ in repo (`ccsdsmo_malc_plusdds/`); `maltcp` off on Windows (pthread) |
| ZeroMQ (libzmq) | 4.3.5 | MPL-2.0 | `malzmq` transport | ✅ B-010 `third_party/libzmq/` (sha256 verified); static, WS/DRAFTS off; no CURVE/libsodium (default OFF) |
| czmq | **3.0.2** | MPL-2.0 | shared C binding of the CNES transports | ✅ B-010 `third_party/czmq/` — **3.x is mandatory** (zctx/zsocket; 4.x removed it), the 3.0.8 assets are not on GitHub → v3.0.2 tag archive; see `third_party/czmq/UPSTREAM.md` |
| Eclipse Cyclone DDS | **0.10.5** | EPL-2.0 OR BSD-3-Clause | Cyclone backend | ✅ B-020 `third_party/cyclonedds/` (15 MB / 1033 files, pruning list in `UPSTREAM.md`; sha256 `ec3ec898…821848`) — **no vendor file edited**: integration lives in the root CMakeLists with directory-scoped variables (`BUILD_IDLC/DDSPERF/TESTING/EXAMPLES/DOCS=OFF`, `ENABLE_SECURITY/LTO/WERROR=OFF`, `CMAKE_SKIP_INSTALL_RULES=ON`; CMP0077 → no CACHE pollution); option `MO_TRANSPORT_DDS_CYCLONE` default OFF; preset `linux-x64-cyclone`; **no idlc/Java codegen in the build** — the topic descriptor `maldds/gen/mo_payload.[ch]` was generated once with vendored idlc 0.10.5 and committed as first-party source (see `maldds/gen/README.md`; PLAN Decisions #6) |
| eProsima Fast DDS + fastcdr + foonathan_memory | to be chosen | Apache-2.0 | FastDDS backend | ⏳ B-030 (heaviest; not compiled while the option is off) |
| cpp-httplib | to be chosen | MIT | REST facade (Phase 3) | ⏳ B-052 (single header, `third_party/`) |
| spdlog | **1.14.1** | MIT | structured logging adapter (B-070): level/sink/rotation/dispatch | ✅ `third_party/spdlog/` — **header-only**, only `include/` + LICENSE + UPSTREAM.md; `SPDLOG_HEADER_ONLY`, no external fmt, no install step |
| Catch2 | **2.13.10** | BSL-1.0 | unit test framework (B-070 and later) | ✅ `third_party/catch2/` — **single-header** (`single_include/catch2/catch.hpp`); moving to v3 would require C++14, hence v2 |
| cJSON | **1.7.18** | MIT | `config/mo_dds_router.json` parsing (B-041) | ✅ `third_party/cjson/` — ANSI C, dependency-free `cJSON.c`+`cJSON.h`; compiled **directly into** `mo_dds` (not patched, does not force its own flags); sha256s in `third_party/cjson/UPSTREAM.md` |
| `third_party/compat/` | in-house | MIT | MSVC shim: `sys/time.h`, `unistd` distinctions | ⛔ blocked by B-004 — `third_party/compat/` does not exist yet; blocker is the MinGW C++ compiler (`mingw64-gcc-c++`) |

## Rules
1. Every vendored directory gets an `UPSTREAM.md`: origin URL, tag/commit, retrieval date, patches applied (as a patch file next to it).
2. System packages are **never linked** (Fedora's libzmq.so.5 etc. are not used) — always link the target built from `third_party` source.
3. Build flags are kept in this table; a flag change requires a VENDOR.md revision.
4. `maltcp`/`malactor` are not part of the build (default option off) — to avoid spreading the pthread/actor dependency.
5. Instead of touching the vendor CMake, shims are used **at the integration points** (no vendor file was edited):
   - `cmake/mod-shim/ClangFormat.cmake`: libzmq+czmq `clang-format` target collision (no-op shadow module)
   - `ZEROMQ_INCLUDE_DIRS`/`ZEROMQ_LIBRARIES` cache short-circuit: in-tree targets instead of czmq's pkg-config-based FindZeroMQ
   - `cmake/CTestCustom.cmake`: keep vendor tests (czmq_selftest) out of ctest
   - `CMAKE_POLICY_VERSION_MINIMUM 3.5`: CMake 4.x ↔ 2015-era vendor CMake compatibility
6. **Header-only vendors** (spdlog, Catch2, cpp-httplib) are **not compiled** via `add_subdirectory`: they are used only through `target_include_directories(... PRIVATE third_party/<x>/include)`. They produce nothing to compile/copy in the deploy package, no `install()` step.
7. **The C++ base is two-tier:** the vendor (`ccsdsmo_malc_plusdds/*`) stays at its own `CMAKE_CXX_STANDARD 11`; our sources (`maldds`, `tests`, `demo`) compile with `MO_CXX_STANDARD` (default **17**, **14** for old MSVC in closed networks). Source: `CMakeLists.txt` header; deploy table: [DEPLOY.md](DEPLOY.md).
8. **The vendor tree is immutable:** **every** source file under `third_party/` must be tracked in git (build outputs excepted). Rationale: two real silent-drop cases were found (2026-11-22) — the `core` pattern in the root `.gitignore` had swallowed Cyclone's `src/core/` directory (427/1034 files), and czmq's own `.gitignore` `czmq_selftest*` pattern had swallowed `src/czmq_selftest.c` which CMake requires unconditionally; both were invisible in existing builds because the files were on disk — the breakage only appeared on a **fresh clone** (air-gap contract = clone + compiler). Therefore: (a) ignore patterns for core dumps are pinned at the root (`/core`), (b) upstream `.gitignore`s inside vendor directories are removed (git metadata, not source), (c) `scripts/check_vendor_complete.sh` (ctest `vendor_complete`) turns any disk↔git mismatch red.