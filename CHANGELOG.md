# CHANGELOG

## 2026-12-13 — B-062 ✅: closed-network verification complete — BACKLOG 30/30 (100%)
- **Closing run** at `3ccfc2d` (clean tree): fresh `git clone` → everything under `unshare -rn`
  (user+net namespace, no network at all): the four Linux configs plain/zmq/cyclone/fastdds
  configure+build+ctest → rc=0, **7/7 tests each**; the **Windows leg** (`mingw-cross` preset,
  configure+build) → rc=0, producing `libmomaldds.a`/`libmo_dds.a` whose objects verify as
  **x86-64 COFF** — genuine Windows binaries from a closed-network clone. Script
  `/tmp/opencode/b062_final_leg.sh`, log `/tmp/opencode/b062_final.log`. REQ-DEPLOY-02 ✅.
- **Terminal state made representable:** with the backlog empty, `check_tracking.sh`'s pointer rule
  ("NEXT TASK names an open item") had no valid state to check. The guard now accepts an explicit
  `BACKLOG COMPLETE` marker **only** when no open item remains and every count already agrees —
  a false claim still fails (mutation-proven); `resume.sh` reports the terminal state instead of
  "record error". The AGENTS.md loop is unchanged for future items.
- **State after:** 30/30 (100%), every phase ✅, every requirement row ✅ — the planned backlog
  (B-000..B-071) is complete. New work enters as a new BACKLOG item.

## 2026-12-13 — B-004 ✅: MinGW cross smoke + in-house MSVC compat shim (REQ-PORT-01)
- **User side:** `mingw64-gcc-c++` 16.2.1 installed → `./scripts/check_cross_mingw.sh` → **"MINGW CROSS
  BUILD: PASS"** rc=0 — full core chain (malutil→malattributes→mal→malbinary→malsplitbinary) +
  momaldds + mo_dds cross-built for Windows x86_64.
- **Two vendor portability bugs** surfaced by the smoke, fixed minimally with justification (Decision 5,
  `44d61b4`): `malutil/src/clog.c` passed `&tv_sec` (`long`) where `time_t *` (`long long` on MinGW-w64)
  is expected — now copied by value into a genuine `time_t`; `malbinary/src/malbinary_decoder.c` used
  BSD-only `bcopy()` — replaced with `memcpy()` (+`<string.h>`). The same `bcopy` pattern in maltcp/malzmq
  left untouched: both OFF in the smoke configuration and outside the core chain.
- **In-house shim `third_party/compat/sys/time.h`** (`05a6efe`): MSVC ships neither `<sys/time.h>` nor
  `gettimeofday()` (needed by clog.c) — `struct timeval` + `gettimeofday` over `GetSystemTimeAsFileTime`
  (100 ns ticks since 1601 → UNIX epoch; constant calendar-verified). Joins the include path for MSVC
  builds ONLY; MinGW/Linux keep native headers and the shim `#error`s on non-Windows. Proven without an
  MSVC host: the shim TU cross-compiles + links under MinGW with the compat dir first on the include
  path. Records: notices row + MIT entry (red `4152a5a` → green), VENDOR.md → landed, DEPLOY.md note.
- **State after:** 29/30 (97%); Phase 0 complete. Remaining: B-062 Windows leg (now unblocked).

## 2026-12-13 — B-006 ✅: file_encoding.c declared out of scope (REQ-BUILD-02 extension)
- **Decision** (PLAN §"Decisions (locked)" #7): the item's carry branch failed four gates — the file is
  POSIX-only I/O (`fcntl.h`/`unistd.h`/`lseek`; would not compile under MinGW, breaking the B-004 smoke
  and the B-062 Windows leg), its golden `.ref` files exist nowhere in the tree (fabricating them from
  our own encoder is circular), it carries upstream bugs (varint/split encoders compare against
  `cfixedbinary.ref`, the wrong golden; invalid `%lud` specifiers), and porting it would be a rewrite
  of CNES code (Decision 5: "changed as little as possible").
- **No wire coverage lost:** the production v1 envelope (`maldds/mo_dds_core.c`) uses only string/uri,
  uinteger, uoctet and the opaque octet-sequence — all guarded portably by the B-002 suite
  (`test/encoding`, both encoders) and `tests/test_dds_core.cpp` (the exact production field
  combination). The primitives file_encoding.c would uniquely add (float/double/blob/time/finetime/
  signed octet) never cross our wire — the opaque-payload constraint bars MAL-typed mapping.
- **State after:** 28/30 (93%); the only open items are B-004 + the B-062 Windows leg — both ⛔ on
  the user-side `sudo dnf install mingw64-gcc-c++`.

## 2026-12-13 — B-052 ✅: REST JSON server + NiFi-compatible wire contract (REQ-API-02)
- **Vendoring (TDD):** cpp-httplib v0.70.0 (single header, MIT) — notices-guard row first (red
  `e9ab60f`), then verbatim drop + UPSTREAM.md + VENDOR.md/notices rows (`36d4565`); download
  user-approved 2026-12-13. Plain HTTP (OpenSSL/zlib OFF) — the server is loopback-first by design.
- **Logic core (`rest/mo_rest_core.{h,cpp}`):** the deep-module seam — channel queues, long-poll
  drain (condvar, injectable clock), windowed tx/rx/errors + per-channel pairs, lazy per-channel
  subscribe. Pure facade + policy config: no httplib, no config files. 7 contract tests
  (`tests/test_rest_core.cpp`, red `213d909` → green `ff7ae0d`, 47 assertions) incl. the
  synchronous-callback no-lock invariant and a concurrent-wakeup joiner.
- **HTTP layer (`rest/mo_rest_server.{h,cpp}` + `rest/mo_rest_main.cpp`):** httplib adapter — the
  four routes map 1:1 onto the core; cJSON bodies; facade status → HTTP (200/400/503/500) with
  stable `mo_maldds_status_name()` strings in error bodies. Policy resolved by the SAME loader as
  the demos (`mo_router_load_config`): missing file keeps defaults, malformed is a hard error
  (an operator-facing service must not serve a policy it could not parse). `d17f53e`.
- **Live evidence:** `scripts/check_rest.sh` — 24 wire assertions (publish order, long-poll really
  waits, EXACT windowed counters, policy serialization, 404, SIGINT graceful stop) + the NiFi
  relay simulation (InvokeHTTP-style post → GetHTTP-style poll → egress). Wired into `verify.sh`
  as the "live REST" step — **VERIFY: GREEN** with it included.
- **Docs:** `docs/MO_REST.md` (wire contract + NiFi InvokeHTTP/GetHTTP property tables + flow);
  DEPLOY.md bin/ line now mentions mo_rest_server (it installs into bin/ like the demos).

## 2026-12-13 — B-063 ✅: THIRD_PARTY_NOTICES.md ships in the deploy package (REQ-LIC-01)
- **Notices file** (1166 lines, repo root, copied into every zip by package.sh/ps1): 15-component
  summary table + verbatim license texts grouped by license — MIT family (CNES MAL stack,
  nlohmann-json, spdlog, cJSON, FileWatch), MPL-2.0 (libzmq + czmq — identical files, diff-verified,
  embedded once), Cyclone DDS (EPL-2.0 + EDL-1.0 + upstream NOTICE.md, heading levels demoted only,
  wording unchanged), Apache-2.0 (Fast DDS + fastcdr — identical, embedded once), BSL-1.0 (Asio +
  PegTL + Catch2, one text + per-component copyright lines), zlib-style (TinyXML2 header comment +
  foonathan_memory — the file's only non-ASCII letter kept verbatim on purpose, noted in the file).
- **Audit beyond the inventory table:** `ar t` on `libfastdds.a` proved PegTL (DDSSQLFilter + xtypes
  idl parser), nlohmann-json (xtypes json serializers) and FileWatch (rtps SystemInfo) compile into
  the shipped library; optionparser/boost/android-ifaddrs do not. VENDOR.md's Fast DDS row revised;
  the maintenance notes keep the audit on record so a future config change re-triggers the question.
- **TDD red→green:** `scripts/check_notices.sh` (component coverage + license-text markers +
  packager wiring) registered as ctest `notices` — red `4f94ebc` → green `15fa4fe`; package proof
  `4d09a29` (zip 232K carries the file at the ZIP ROOT); `scripts/verify.sh` GREEN (matrix trees
  all carry the new test).
- **Record fixes:** README czmq "LGPL-3.0" → MPL-2.0 (the vendored `third_party/czmq/LICENSE` is
  MPL-2.0); sweep exception clause extended to verbatim license/attribution quotes; DEPLOY.md
  notices line updated (the file ships now).

## 2026-12-13 — B-061 ✅: deploy packaging — install surface + consumer gate + zip (REQ-DEPLOY-01)
- **Install/export surface:** the top-level packaging block installs exactly the DEPLOY.md list —
  `include/momaldds/mo_maldds.h`, `lib/libmomaldds.a` exported as `moMalDDS::momaldds`
  (`moMalDDSConfig.cmake` + Version + Targets), `config/mo_dds_router.json`, `models/TestArea.xml`,
  `bin/` (operator tools always, demos with a transport). `CMAKE_INSTALL_LIBDIR` FORCE `lib` (stale
  lib64 cache entries from pre-convention trees would silently split the package). Shared mode:
  best-effort runtime-lib install.
- **Vendor scatter suppressed, both mechanisms measured** with minimal repros (2026-12-13): the MAL
  tree's `cmake/LibraryConfig.cmake` install rules gated behind new `MO_INSTALL_MAL_LIBS` (default
  OFF; vendor files stay verbatim — ON restores upstream CNES behaviour); vendor DDS trees via
  `CMAKE_SKIP_INSTALL_RULES` scoped around the `add_subdirectory` + a configure-time no-op stub
  `cmake_install.cmake` at the exact path the parent's install script includes unconditionally
  (scoped skip without stub → dangling include; leaked ON → kills our own packaging rules).
- **Consumer gate (TDD red→green):** `tests/consumer/` fixture + `tests/run_install_consumer_test.sh`
  registered as ctest `consumer_install` — install → `find_package(moMalDDS)` → build → run. Red
  first (`4dec0ab`), then green in all five trees including fastdds (double stub) and shared mode
  (run step proves the `.so` contract via `LD_LIBRARY_PATH`; harmless in static mode: the facade is
  libc-only, nm-verified).
- **Zip packaging:** `scripts/package.sh` + `package.ps1` — build via the existing preset flow, then
  `deploy/mo_maldds-<ver>-<preset>.zip` with contents at the ZIP ROOT (`unzip -d <empty-dir>`
  yields the package tree directly). Version read back from the installed
  `moMalDDSConfigVersion.cmake` — single source of truth stays `project(... VERSION ...)`. Step 0
  cleans the prefix first — measured: a Nov-21 pre-B-061 install had leaked `bin/bar` + the MAL
  libs into the first zip. Package-root extras (THIRD_PARTY_NOTICES.md = B-063, per-OS READMEs)
  copy in when present, skipped silently until then.
- **Docs:** DEPLOY.md one-shot package flow replaces the "not written yet" lines (zip layout +
  consumer unzip instructions); `build.ps1` param fixed (`-Config` → `-Preset` — the script never
  had a `-Config` parameter).
- **Evidence:** `./scripts/package.sh` → `deploy/mo_maldds-0.1.0-linux-x64.zip` (212K, surface =
  exactly the DEPLOY.md list) → unzip to scratch → consumer fixture find_package via
  `CMAKE_PREFIX_PATH` only → build → run **"consumer OK"** rc=0; `scripts/verify.sh` **GREEN**
  (matrix plain/zmq/cyclone + tracking + vendor + logging). Commits: `4dec0ab`, `56da9cb`,
  `79f4fc9`.

## 2026-12-13 — B-043 ✅: threshold calibration measured — 8192 B is NOT calibrated (REQ-FUNC-06)
- **Tool:** `tools/mo_bench` — size-sweep latency bench over the cyclone↔fastdds pair (exactly
  the pair `mo_policy_decide`'s size threshold chooses between; ZMQ excluded: its vtable has
  no send/recv ops and the item rule forbids ZMQ↔DDS tuning). In-process round-trip (the
  B-021/B-031 pattern), one outstanding message at a time, `CLOCK_MONOTONIC` µs around the
  real send/recv (B-042 basis), payload verified bit-identical, 16 warmup round-trips
  discarded, geometric ×2 sweep 64 B..256 KB × 200 samples. CSV out, crossover verdict on
  stderr, script-friendly exit codes. Built in every configuration (transport-independent
  discipline; skips whatever backend is not compiled in).
- **Pure maths:** `mo_bench_stats` (TDD red→green, 3 cases / 160 assertions) — overflow-safe
  sweep geometry, percentile with the `mo_router_percentiles` index convention (copy-sorted),
  crossing size. Lives in `mo_dds` + the unit-test target like `mo_policy.c`.
- **Result (two agreeing runs, build-bench tree: Release, cyclone+fastdds ON,
  `-DSANITIZER=OFF` — cyclonedds and fastdds both declare a SANITIZER cache entry, only one
  can own it; the command line settles it):** cyclone p50 wins every size ≤ 131072 B (gap
  grows 1→23 µs); fastdds wins only at 262144 B — the sweep ceiling (136/133 µs vs 338/331 µs)
  — and there its p99 tail is ~9× worse (3289/5258 vs 375/396 µs). **Verdict: the 8192 B
  default is NOT calibrated**; the true crossover is ≥ 262144 B and unknown above it.
- **Disposition:** report in docs/BENCH.md (method, data, limitations, recommendation). The
  threshold is an operator knob (`size_threshold_bytes` in config/mo_dds_router.json); moving
  the compiled-in default or revisiting locked decision #1 (fastdds = large messages) is a
  user decision with the data in hand. Follow-up candidate (separate item): fastdds p99 tail
  at 256 KB. docs/MO_ROUTER.md §limits anchor resolved; README docs map + tree updated.
- **Evidence:** `scripts/verify.sh` full matrix **GREEN**; build-bench ctest 5/5 (71 cases /
  1054 assertions incl. both backends' smokes); smoke verdicts reproducible. Pointer: user
  decision 2026-12-13 — reordered to **B-061** (packaging, no network); B-052 parked pending
  the cpp-httplib download approval.

## 2026-12-13 — B-031 ✅: FastDDS backend over the C++ API — pubsub/invoke pass verbatim (REQ-FUNC-04)
- **Scope:** `maldds/backend_fastdds.cpp` implements the `mo_backend_ops` vtable over the
  vendored Fast DDS 3.6.3 C++ API (C++17 — the item text said `.c`; the FastDDS API is C++,
  the wrapper is the C-callable vtable impl, same contract as `backend_cyclone.c`):
  participant + type registration, shared topic registry (FastDDS `create_topic` fails on
  duplicate names, unlike Cyclone's lookup-on-name), lazy writers, WaitSet + per-reader
  StatusCondition poller, take + `return_loan` recv, strict teardown order (writers →
  readers → publisher/subscriber → topics → participant — `delete_participant` refuses with
  active entities). QoS RELIABLE + TRANSIENT_LOCAL + KEEP_ALL (B-023 rationale), domain from
  `MO_DDS_DOMAIN` else the port arg, MODS/MODC payload via `mo_dds_payload_encode/decode`
  (codec transparent). Hand-written `TopicDataType` for the opaque envelope (no idlc/Java
  codegen — locked constraint), XCDRv1/PLAIN_CDR, `sequence<octet>` wire layout mirrors the
  vendored fastddsgen reference. Registered in `backend_registry.c` Phase 2; demo + testarea
  gates accept `MO_TRANSPORT_DDS_FASTDDS`; `fastdds` appended to the default backend chains
  + usage in both demo mains.
- **Root cause (found via the live demo; the unit smoke passed by accident):** Fast DDS
  3.6.3's writer payload pool requires `payload_initial_size > 0` (= `max_serialized_type_size`);
  `TopicPayloadPool::get()` returns nullptr at 0 → the registry proxy dereferences a null
  inner pool in `reserve_history()` → SIGSEGV on the first write. The smoke never hit it
  because writer and reader shared one topic name (the writer reused the reader's proxy; the
  reader side adds +3, never zero). Fix: `max_serialized_type_size = MO_DDS_CHUNK_THRESHOLD`
  (every MODS envelope is ≤ that by construction; MODC samples grow via
  PREALLOCATED_WITH_REALLOC), `is_bounded()` stays false. Regression test added: writer to a
  topic with no local reader + TRANSIENT_LOCAL late-reader delivery (red: SIGSEGV → green).
- **Evidence:** TDD red `a8c2e6e` (`mo_backend_available("fastdds")` → 0, rc=2) → green;
  `[fastdds]` **3 cases / 77 assertions** · fastdds tree **65 cases / 840 assertions** ·
  ctest 5/5 · live pubsub (3 processes, domain 45) + invoke (domain 46) over
  `--backend fastdds` reproduce the B-013/B-014 outputs verbatim, all exit 0 · cyclone tree
  rebuild + ctest 5/5 unaffected · `scripts/verify.sh` full matrix **GREEN** ·
  `check_tracking.sh` OK.
- **Pointer:** moved B-031 → **B-043** (size-based benchmark / threshold calibration; Phase
  2b complete 2/2 — the 8192 B threshold is now measurable with a working FastDDS path).
  Also fixed a stale PLAN.md phase-table row (Phase 3 said 0/5 after B-051 ✅ — record rot).

## 2026-12-12 — B-030 ✅: Fast DDS 3.6.3 vendored + offline static build (REQ-VEND-01)
- **Scope:** `third_party/fastdds/` = v3.6.3 tag archive (sha256 `5e1b8b97…82650f`,
  ~103 MB / 5620 files tracked) with the submodule pins expanded as commit archives
  (fastcdr `6dc3f359` = v2.3.8, asio `ed6aa8a1` = 1.34.2, tinyxml2 `8c8293ba` = 6.0.0 —
  sha256s in `third_party/fastdds/UPSTREAM.md`); `third_party/foonathan_memory/` =
  v0.7-4 (129 files; the upstream `foonathan_memory_vendor` wrapper git-clones at
  configure time → air-gap violation, so the library is vendored directly and surfaced
  through the first-party shim `cmake/shim/foonathan_memory/foonathan_memory-config.cmake`).
  **No vendor file edited** (only `.gitignore`/`.gitmodules` git metadata removed,
  rule 8b precedent).
- **Integration:** root `CMakeLists.txt` option `MO_TRANSPORT_DDS_FASTDDS` (default OFF,
  directory-scoped variables — Cyclone precedent): in-tree `THIRDPARTY_{fastcdr,Asio,TinyXML2}=ON FORCE`,
  `SECURITY/NO_TLS/SQLITE3_SUPPORT/EPROSIMA_BUILD/COMPILE_TOOLS/BUILD_TESTING/FOONATHAN_MEMORY_BUILD_TOOLS=OFF`,
  `CMAKE_SKIP_INSTALL_RULES=ON`; preset `linux-x64-fastdds`; `.gitignore` exception for the
  shim's package-config file (shims are source, not generated artifacts).
- **Evidence:** `cmake --preset linux-x64-fastdds` rc=0 · full build rc=0 (0 errors) →
  static `libfastdds.a` 39 MB + `libfastcdr.a` 202 KB + `libfoonathan_memory-0.7.4.a`
  708 KB · ctest 5/5 in the fastdds tree · `NO_TLS` proven (zero `SSL_/EVP_/CRYPTO_/OPENSSL_`
  undefined symbols; `LINK_SSL` absent from the cache) · tinyxml2 consumed (237 symbol hits,
  compiled from source) · `check_vendor_complete.sh` OK (8124 files) · `scripts/verify.sh`
  matrix (plain/zmq/cyclone) **GREEN** — default tree unaffected · `check_tracking.sh` OK.
- **Pointer:** moved B-030 → **B-031** (FastDDS C wrapper is the direct continuation;
  B-043's threshold benchmark needs a *working* FastDDS path, so it follows B-031).

## 2026-12-10 — B-051 ✅: pure-C facade `libmomaldds` with frozen contract + Catch2 contract tests (REQ-API-01)
- **Scope:** `include/momaldds/mo_maldds.h` (public C API: init/publish/subscribe/invoke/register;
  no DDS/MAL types leak), `maldds/mo_maldds.c` (~329 lines, static library
  `add_library(momaldds STATIC)` with `PUBLIC $<BUILD_INTERFACE:.../include>`),
  `tests/test_maldds.cpp` (7 cases / 109 assertions, red→green). `tests/CMakeLists.txt`
  no longer compiles `mo_maldds.c` into `mo_unit_tests`; it links `momaldds`.
- **Behaviour notes:** the facade has no backend/transport calls yet — `poll` is a
  documented no-op, `publish` returns OK with no subscriber; error-check order
  arg → `ERR_EXISTS` → `ERR_FULL` → `ERR_NOMEM`. Packaging (install/export rules,
  `moMalDDSConfig.cmake`) deliberately deferred to B-061 (scope discipline).
- **Evidence:** `./build/tests/mo_unit_tests` → **All tests passed (763 assertions in
  62 test cases)** · `ctest` 5/5 · `scripts/check_tracking.sh` → OK (21/30, 70%) ·
  `scripts/verify.sh` → **VERIFY: GREEN**.

## 2026-12-10 — B-071 ✅: all documentation in English + guard-token migration (REQ-DOC-02)
- **Scope:** root **README.md (new, EN)** — quick start, build matrix/presets, repo layout,
  guard-script table, reproducible evidence commands, vendor/license summary; plus full EN
  translation of ARCHITECTURE / VENDOR / CHANGELOG (tail: B-041 policy engine, B-070 logging,
  B-012/B-013 demos, Phase 0/1 entries) / DEPLOY / REQUIREMENTS / BACKLOG / PLAN / AGENTS /
  docs/MO_LOG / docs/MO_ROUTER and 6× `third_party/*/UPSTREAM.md`.
- **Token migration (same change, otherwise the `tracking` guard goes red):** `SIRADAKİ İŞ`→
  `NEXT TASK`, `İlerleme:`→`Progress:`, `kanıt:`→`evidence:`, `sonraki:`→`next:`,
  `bağımlılık:`→`depends:`, `Sonraki iş`→`Next task`, `Engeller`→`Blockers`,
  `Yeniden planlama`→`Replanning`; anchors retargeted (`PLAN.md#decisions-locked`,
  `ARCHITECTURE.md#policy-engine-phase-2c`). The only surviving Turkish characters are the
  three intentional B-071 self-references quoting the migrated tokens.
- **Repairs:** heading-collision artifacts from earlier edits (missing newline before `##` /
  table rows in AGENTS.md and PLAN.md, incl. the replan-table header line).
- **Evidence:** `scripts/check_tracking.sh` → OK (20/30, 67%, Docs 1/1) ·
  `scripts/check_test_hygiene.sh` rc=0 · `scripts/check_vendor_complete.sh` rc=0 ·
  `scripts/verify.sh --quick` → **VERIFY: GREEN** (tracking, vendor, 4× ctest trees 5/5).

## 2026-12-08 — B-042 ✅: JSONL decision log + backend stats window live on the real send path (REQ-REP-01)
- **Evidence (live, multi-process):** `scripts/check_routing.sh build-zmq` rc=0 — three-role pubsub
  (broker+publisher+subscriber, OS-selected ports + `--map`) ran with `MO_ROUTER_WINDOW_SEC=1` + JSONL;
  **10 decide + 6 stats** records, no duplicate keys; strict audit: decide has the full field set
  (backend, policy_backend, decision, reason, fell_back, size_bytes, interaction, msg_id,
  latency_us, status), `Σ(stats.tx) == number of decides` (tx=10, rx=8), tx>0/rx>0.
  Invoke demo verified manually (decide=3, INVOKE, tx/rx consistent).
- **Wiring:** `demo/src/app_router.c` — process singleton + note_tx/note_rx helpers; the notes wrap
  the REAL send/receive calls in the ported CNES app files (latency = CLOCK_MONOTONIC µs measured
  around the call, rc<0 included). **Vendor trees untouched (0 lines)** — the real counters replace
  the ZMQ vtable's always-0 tx/rx into `mo_backend_t.stats` (see docs/MO_LOG.md §7).
- **Shutdown choreography (B-023 single-exit rule):** `mo_app_router_stop()` flushes the last partial
  window before the log sinks close; `mo_app_router_shutdown()` releases the lock after the actor
  threads are joined (the `g_started` flag prevents UB of locking a destroyed mutex — notes go no-op).
- **Unit + matrix:** `tests/test_router.cpp` 9 cases / 109 assertions; suite 55 cases / 654
  assertions; `ctest` 5/5 (plain+zmq+cyclone matrix); `check_logging.sh` rc=0 (no regression);
  `scripts/verify.sh` GREEN.
- **Documentation:** docs/MO_ROUTER.md §5 (runtime wiring + evidence) / §6 (honest limits: `reason`
  empty on the size branch, single-slot divergence, last window not flushed on SIGKILL);
  MO_LOG.md event table got `mo.routing.stats` + the real counter source; ARCHITECTURE.md
  "Known limit" decision-≠-record item updated as delivered.
- **Ordering decision:** the pointer moved to B-051 — B-043/B-030/B-031 vendor chain awaits network
  download approval (AGENTS.md "not done without asking"; the user was asked, no answer came);
  B-051 is the only item that can start without approval and it opens the Phase 3 chain (B-052/061/062/063).

## 2026-12-06 — B-023 ✅: pubsub+invoke demos over Cyclone DDS — Phase 2a closed (REQ-FUNC-03)
- **Evidence (live, multi-process):** pubsub scenario `MO_DDS_DOMAIN=42 --backend cyclone`
  (3 processes, NO `--map` — DDS does its own discovery): subscriber REGISTER→ACK→
  **NOTIFY**→testupdate resolution (`src_uri`, `firstsubkey = MY FirstSubkey`,
  `content_0 = hello world !!!!`)→"Subscriber done."→DEREGISTER→exit 0; publisher full
  chain (PUBLISH_REGISTER→ACK→PUBLISH MSG→DEREGISTER→ACK) exit 0; broker processed four
  interactions (register/publish_register/publish/deregister). invoke: consumer
  `testinvoke_ack: 2, 0`→`testinvoke_response: 3, 0`→"Consumer done." exit 0; provider
  "Provider done." + clean exit with SIGTERM. **zmq regression:** the same scenario reran
  on the zmq tree with identical output (ARCHITECTURE §Demo commands).
- **Root cause (measured):** CNES applications write the first message inside `initialize()`,
  BEFORE DDS discovery matching — with default best-effort/volatile QoS the sample was
  silently dropped and the scenario stalled on the first hop. **Fix (`backend_cyclone.c`):**
  RELIABLE + TRANSIENT_LOCAL + KEEP_ALL — the writer keeps the sample until a matching
  reader acks; delivery no longer depends on discovery timing. KEEP_ALL is unbounded —
  not a problem at demo scale (a depth limit would be measured in the B-043 benchmark).
- **Actor layer (`demo/pthread_actor/`):** the cyclone tree has no czmq/malactor —
  a pthread shim 1:1 compatible with the `mal_actor_*` API (terminate = flag, poll
  timeout = 100 ms, `zclock_sleep` macro in the shim header). Demo sources
  (pubsub_app_*, invoke_app_*, app_shutdown) compile **unchanged**; the shim only
  enters the include path while `MO_TRANSPORT_ZMQ` is OFF. Per VENDOR.md rule 4:
  the actor dependency does not spread into the cyclone tree.
- **Demo mains:** `mo_backend_start` semantics differ (zmq blocks in zloop,
  cyclone returns immediately) — a unified exit rule was added: `g_stop` flag (signal /
  `*_stop_transport`) OR all actors dead. Default backend zmq→cyclone
  fallback; usage documents `MO_DDS_DOMAIN` + "--map not needed with cyclone".
- **CMake:** demo gate is `MO_TRANSPORT_ZMQ OR MO_TRANSPORT_DDS_CYCLONE`; `testarea`
  (transport-independent generated types) was moved out of the ZMQ gate; the cyclone tree
  links the `mo_demo_actor_pthread` shim instead of malactor.
- **Note (CNES semantics):** actor order matters — the subscriber must REGISTER
  BEFORE the publisher publishes; the broker only NOTIFYs registered subscribers (on the first run
  the publisher published 1 s early and the NOTIFY never went — measured and documented).
- **Evidence gate:** ctest plain/zmq/cyclone **5/5** (cyclone 49 cases / 599 assertions —
  the QoS swap did not break the B-021/B-022 guards); `scripts/verify.sh` GREEN rc=0.
  Pointer moved to B-042 (Phase 2c: real tx/rx counters + JSONL decision log).

## 2026-12-06 — B-022 ✅: chunk layer — MODC outer framing + guards + backend e2e
- **Replan (see PLAN "Blockers" 2026-12-06):** the `malsplitbinary` chunk mechanism is
  not a chunking mechanism but a MAL encoding form with a bitfield — chunking was designed
  as **outer framing** in our own layer; the v1 (MODS) envelope is preserved byte-for-byte,
  decode branches on the magic (MODS → v1 path, MODC → reassemble + decode v1). The single
  entry point did not change.
- **Frame (`maldds/mo_dds_core.[ch]`):** `"MODC"` + version(1) + `v1_len` + `chunk_size`
  + `chunk_count` (BE u32) + v1 envelope bytes; total length exactly `17 + v1_len`, chunks are
  contiguous slices of v1. Encoding wraps any envelope above the threshold (`MO_DDS_CHUNK_THRESHOLD` 8192 — a named
  constant, to be moved into the router config in B-042); decode validates every field: zero fields,
  coverage shortfall, non-minimal count (empty final chunk), length mismatch,
  corrupt version/magic → all rejected. 64-bit geometry math (overflow symmetry).
- **Tests (TDD — red first, then green):** `tests/test_dds_core.cpp` 8 cases /
  228 assertions `[dds-core]`: large-payload roundtrip (3×threshold+101 B), inner-slice identity
  with direct v1 decode, 8 corrupt-frame guards, threshold selection (small → MODS,
  threshold+1 → MODC). `tests/test_backend_cyclone.cpp` 3 cases / 54 assertions `[cyclone]`:
  threshold+1000 B body publish→receive **over a real Cyclone participant**,
  bit-identical — the backend codec calls the frame codec without knowing it (transparent).
- **Evidence:** full suite plain **46 cases / 545 assertions**, cyclone **49 cases / 599
  assertions**; `ctest` 5/5 (build + build-cyclone); `scripts/verify.sh` GREEN rc=0.
  Pointer moved to B-023 (Phase 2a closing: demos with `--backend cyclone`).
- **Record correction:** the header comment "authentication_id … (v2, see B-022)"
  was inconsistent (B-022 carries no authentication) — fixed to "a v2 concern; no backlog item yet"
  (promised in replan step 4).
- **Process note:** `mo_dds_core.c` compiles in every configuration (unit-test policy);
  the cyclone gate only adds the backend + `gen/mo_payload.[ch]` (fixed in 1e6d8c9).

## 2026-12-05 — B-021 ✅: Cyclone backend smoke — vendored `libddsc` carried real data for the first time
- **`maldds/backend_cyclone.c`** (vtable: create/start/stop/destroy/mal_ctx) + registry
  entry behind the `MO_HAVE_CYCLONE` gate (does not compile in a tree without cyclone — CMake condition).
  Topic: opaque `octet sequence`; the descriptor is a one-time idlc artifact
  (`idl/mo_payload.idl` → `maldds/gen/mo_payload.[ch]`; the build never runs codegen —
  PLAN Decisions #6, `maldds/gen/README.md`).
- **Codec v1 envelope** `maldds/mo_dds_core.[ch]`: "MODS" + version byte + malbinary
  header+body; absent-default strings encode as empty (the malbinary encoder
  falls back to `strlen` on NULL). The backend publish→receive path was verified end-to-end
  over this envelope → the codec part of B-022 effectively landed (remaining: chunking + `test_dds_core.cpp`).
- **Root cause — Cyclone 0.10.5 loan semantics:** a `dds_take` sample with a NULL buffer
  is a **reader-loan** (cached in the reader, `rd->m_loan`); freeing it with
  `dds_sample_free` caused a double-free at `dds_reader_delete` (`free(): invalid pointer`;
  GDB: `dds_reader_delete → sertype_default_free_samples → malloc_printerr`).
  Fix: `dds_return_loan`. **Rule:** a `dds_take` sample with a NULL buffer is never
  freed by us — the loan is returned.
- **Real cleanup restored:** `dds_delete(participant)` + `dds_delete_qos`;
  the reader endpoint is deleted at destroy. The topic is **intentionally not deleted** —
  `dds_create_topic` is a name+participant lookup; topic+type+writer are recovered with the participant.
- **Evidence:** `test_backend_cyclone` 2 cases / 30 assertions `[cyclone]` PASS; full
  suite 40 cases / 347 assertions; `ctest` (build-cyclone) 5/5; `scripts/verify.sh`
  GREEN rc=0 (plain/zmq/cyclone matrix + live log). Pointer moved to B-022.
- **CNES header fix (PLAN Decisions #5 — minimal, noted here):**
  the `extern "C" {%` typo in `mal_endpoint.h` / `mal_poller.h` was fixed;
  the headers were uncompilable for a C++ consumer.

## 2026-12-05 — fix(process): stall clock off-by-one — completion was attributed to the parent commit
- **Bug:** `stall_check.sh` walked the BACKLOG history new→old and wrote the `[x]` delta
  between two commits against the **older** commit's sha/ts; but the delta is produced by
  the **newer** commit. Result: B-021's own completion commit (4e709ad) was attributed to
  the replan commit 5 days earlier (7660cf4) → false STALL (rc=2) + a ghost "effort but no output".
  The same bug existed in historical reports: item IDs were correct (delta set), but the
  timestamp was always one commit stale.
- **Fix:** `added` is now written against the new commit (`prev_meta`). The `removed`
  (revert) path is unchanged — there the older commit is where the item was completed, and
  the report text ("…item completed in commit … re-opened") reflects that.
- **Evidence:** after the fix `stall_check.sh` → "Last completion: B-021 … commit
  4e709ad, 0s 9dk ago", STALL: NONE rc=0. Temp clone + `git revert 4e709ad`
  → [revert] B-021 caught, attribution still 4e709ad. Discovery: during the B-021 closeout
  `resume.sh` showed a 5-day "stall" immediately after the completion commit.

## 2026-11-30 — 2nd trigger of the 1-hour rule: B-021 split into three items
- **Root cause:** old B-021 (core mapping + Cyclone backend + 2 demos, size L) did not fit
  the 1-hour rule; because the demos only accepted `--backend zmq`, the item could not produce
  visible progress before its whole completion. 8 days (699051 s) had passed since the last
  completion (B-016), with only 2 process commits in between.
- **Decision:** B-021 → **B-021** smoke (vtable + opaque topic + 1 raw payload, S) →
  **B-022** `maldds_core` mapping + unit tests (transport-independent, M) →
  **B-023** demos with `--backend cyclone` (M). REQ-FUNC-03 completion item
  was bound to B-023; the second row of PLAN "Blockers" was written; the "📍 WHERE WE ARE" order was re-
  numbered (12 open items). Progress 15/29 (52%).

## 2026-11-22 — 1-hour rule: git-derived progress clock + replanning procedure
- **`scripts/stall_check.sh`**: implements the user rule — rc=2 (go back to planning) if no `[x]`
  within 1 hour. The clock is **derived from git**: the last commit that increased the `[x]`
  count in the BACKLOG.md history = last completion (item + time). No state file →
  it cannot go stale; a completion not in git is not a completion. The report judges blockers *relative
  to the next job* (dependencies waiting on the queue are separated as information),
  catches guard reds and **reverts** (a completed item being re-opened).
  Deliberately **not in ctest**: elapsed time is not a build error.
  `--note` leaves a trace in `.mo/attempts.log` (gitignored; evidence lives in git).
- **`scripts/watchdog.sh`** (+ `scripts/systemd/` user units): the clock keeps working even when nobody
  watches; on stall it writes `.mo/stall_alerts.log` + a replan command.
  It **refuses to change the plan** — that decision is not the script's job.
- **`resume.sh`** now shows the progress clock at the start of every session;
  **`check_tracking.sh`** checks the existence of the AGENTS §"Replanning" and PLAN §"Blockers"
  sections as part of the mechanism (mutation: delete the sections → FAIL).
- **The rule's first trigger produced its first lesson:** by the clock there had been no `[x]` for 2s51d,
  because the last commits (mechanism + test_hygiene) were **unplanned work**. The procedure
  was applied: the root cause was written into PLAN.md "Blockers", the work was closed as B-016 with evidence
  (retroactively — the item was written after the work; that is proof the clock works),
  and the new rule: **`[x]` without a commit = a planning defect**. Progress 15/27 → 56%.
- **Verification:** `stall_check.sh` limit=1 → rc=2 (time blocker + B-004 ⛔), limit large
  → rc=0; regression caught with a temp clone; non-git directory rc=1; `advance_next` 4 paths
  rc=1/1/2/0; a guard red leaks into the report; `check_tracking.sh` was first RED
  (sections missing) → GREEN after adding them (TDD).


## 2026-11-22 — Work-without-asking mechanism (AGENTS.md + resume/advance_next/verify) and a measured test bug
- **Mechanism:** `AGENTS.md` (work protocol without waiting for approval, with its boundaries) + three scripts:
  `scripts/resume.sh` (single entry point: git status, **NEXT JOB** + acceptance criteria + dependency,
  build-tree freshness, next command), `scripts/verify.sh` (evidence gate; `--quick` guard+ctest on existing
  trees, full mode a clean `plain/zmq/cyclone` matrix + live SIEM check),
  `scripts/advance_next.sh` (moves the pointer in BACKLOG+PLAN **together**; refuses to move to a completed/nonexistent
  item, rolls back on guard red). `check_tracking.sh` checks all three:
  BACKLOG↔PLAN pointer consistency and the presence of the mechanism files are now test subjects.
- **Measured bug (the guard's first job):** reconfiguring `build-shared` turned `mo_unit_tests`
  red — `mo_log_severity_name(x) == "DEBUG"` compared **addresses**; in the static build the two
  literals merged into the same address so 6 checks passed by accident, and they failed in the shared build.
  The test was fixed to compare content with `std::string(...)`. A test that passes/fails without changing
  the code is a test that hides the bug.
- **New guard:** `scripts/check_test_hygiene.sh` (ctest `test_hygiene`) — reads APIs returning
  `const char *` **from the headers** (new APIs are covered automatically), turns red any call in tests
  compared to a literal with `==`/`!=`. Verified by mutation (bad line restored → rc=1).
- **Record honesty:** B-003's "static+shared tests PASS" evidence was only `malbinary_roundtrip` that day
  (tests/ was not registered in those trees) — a note was added, both trees were reconfigured and
  **re-proven as 5/5 ctest PASS**. All four build trees refreshed (a stale tree now shows as
  **STALE** in `resume.sh`/`verify.sh` output, it is not counted as "OK").
- **Verification:** `verify.sh --quick` → 4 trees × 5 tests PASS, green; `advance_next.sh` four paths
  (completed/nonexistent/bad format/no-op) rc=1/1/2/0 as expected.


## 2026-11-22 — B-020: Eclipse Cyclone DDS 0.10.5 vendor + in-tree build (Phase 2a entry)
- **Vendor:** cyclonedds `0.10.5` tag archive (no release asset) → `third_party/cyclonedds/`,
  15 MB / 1033 files, sha256 `ec3ec898…821848`, `UPSTREAM.md` (origin, pruning list,
  build flags, **applied patches: none**). 11.x was deliberately not chosen: on an air-gapped target
  we don't want behavior surprises; the last release of the 0.10 line.
- **Pruning (5.5 MB):** `docs/dev|manual` (`BUILD_DOCS`+Sphinx only), `examples`, `fuzz`,
  `.azure`, `WiX`, CI files. `docs/CMakeLists.txt` was **preserved** — the root CMake adds it unconditionally;
  every path's CMake reference was verified before pruning, `.gitmodules` was empty (no submodules).
- **Integration without touching the vendor:** `MO_TRANSPORT_DDS_CYCLONE` in the root `CMakeLists.txt`
  (default **OFF** → the existing with-zmq/without-zmq matrix stays as-is). Flags are **directory-scoped
  normal variables**: because the vendor's `cmake_minimum_required(3.16)` makes CMP0077 NEW,
  `option()` sees them and **the CACHE is not poisoned** (our `BUILD_TESTING`/ctest behavior
  is not broken). `CMAKE_SKIP_INSTALL_RULES=ON`: Cyclone's `install()` rules
  do not leak into the deploy prefix (the packaging decision is ours, in B-061).
- **Critical decision:** **idlc/Java codegen will not be used.** The DDS topic is hand-defined as an opaque
  `octet sequence`; the MAL header+body is already serialized with malbinary — a second serialization
  layer and an extra toolchain are unnecessary. This is binding for preserving the air-gap rule (B-021).
- **Verification:** isolated raw tree (GCC 16, CMake 4.x) configure+build rc=0, **0 errors** (2 warnings),
  ~60 s; inside the project `cmake --preset linux-x64-cyclone` → `lib/libddsc.a` 2.2 MB,
  `nm` → `T dds_create_participant`; `ctest` **3/3** and `ctest -N` shows only our 3 tests
  (vendor tests were not included); `cmake --install` → **no** dds files in the prefix;
  no `cyclonedds` reference in the default + zmq trees (reconfigure rc=0).
- New preset `linux-x64-cyclone` (configure+build). The VENDOR.md line was aligned with reality.
  Progress **14/26 (54%)**. **Next task: B-021** — Cyclone backend (the `cyclone`
  name in policy is no longer an empty promise, the library is ready; the backend is not).
- **Two real air-gap bugs found during vendoring** (separate commit `699581b`): the `core`
  pattern in the root `.gitignore` was swallowing `third_party/cyclonedds/src/core/` (427/1034 files),
  and the `czmq_selftest*` pattern in czmq's own `.gitignore` was swallowing `src/czmq_selftest.c`
  which CMake requires unconditionally — both would break the build on a **fresh clone** but
  did not show up in this tree (the files were on disk). Now `scripts/check_vendor_complete.sh`
  (ctest `vendor_complete`) makes disk↔git discrepancies red; VENDOR.md rule 8.

## 2026-11-22 — record review: progress is now machine-verified, next task declared
- **`scripts/check_tracking.sh` (new, `tracking` in ctest):** re-counts the progress number
  from the items (anchor-independent regex), compares against the phase headers and REQUIREMENTS status;
  `[x]` → `evidence:` and open item → `next:` are required; the NEXT TASK marker must point at
  an open item. **Written red→green:** the first run caught 4 real inconsistencies
  (`Phase 0 [4/6]`→5/6, `Phase 1 [0/5]`→5/5, REQ-FUNC-05 `⏳` but B-041 ✅, 12 open items
  with no `next:` field). From now on record rot breaks `ctest` — there are no hand-held numbers.
- **Findings and fixes:** (a) the counts could not be audited with `grep '^- [ ]'` (items
  carry an anchor prefix) → the script counts anchor-independently; (b) DEPLOY.md suggested
  **nonexistent** `scripts/package.sh/ps1` commands → marked "⏳ B-061", and in its place
  the `cmake --install --prefix` that works today was written; (c) the orphan TODO in `file_encoding.c`
  is now item **[B-006](BACKLOG.md#b-006)**; (d) unit-test infrastructure that had been built
  but never tracked was closed with evidence as **[B-015](BACKLOG.md#b-015)/[REQ-TEST-01](REQUIREMENTS.md)**.
- **Visibility:** the **📍 WHERE WE ARE** board in BACKLOG (next task + rationale + first step +
  verified base + a table of order/dependency/size/risk for the 13 open items); `next:` and dependency in
  every open item; a **Status** column and a `Next task` row in the PLAN.md phase table.
- **Dependency reality:** B-043 (threshold calibration) depends on **B-020 + B-030** — measurement is
  meaningless while compiling with a single transport; B-051 is deliberately behind B-042 (freezing the interface
  before the report shape is known costs breakage later).
- Progress **13/26 (50%)** — the denominator grew by two items (B-006 open, B-015 closed→open record).
  **Next task: B-020** — cyclonedds vendor (acceptance criteria in BACKLOG).

## 2026-11-22 — B-041: routing policy engine + `mo_dds_router.json` + probe tool
- **Decision engine (REQ-FUNC-05):** `mo_policy_decide()` — pure, allocation-free C; signal order
  **override → type rule → size threshold (8192, inclusive) → QoS-3 capability → health/fallback**.
  Availability in a single load: `enabled=0` is never selected at any step; health only
  changes routing when fallback is on; a backend without reporting counts as healthy. If no backend exists, **no invention**:
  `unavailable` + `-1`. If no backend can carry QoS-3, the message is **rejected** (no silent drop).
- **Config:** `config/mo_dds_router.json` + `mo_policy_config_load_json/file()` (cJSON 1.7.18 vendor).
  Strictness is asymmetric: unknown keys are ignored (forward compatibility), **a known key with the wrong
  type is rejected and names the key**; the `backends` section replaces the default table; a rule may not point
  at an undefined backend (typo = load error, not "random routing"); the tables
  are not truncated (reject above 8 backends / 16 rules); a failed load falls back to defaults.
- **Tool:** `tools/mo_router_probe` — asks for a decision from a real file, produces a
  `mo.routing.decide` SIEM record; exit codes `0/2/3` (routed / config error / rejected). Transport-independent —
  it is built even when every transport is off.
- **Tests:** 13 new cases / 106 assertions (total 38 cases / 317). Written with red→green TDD;
  the first red run caught a real design mistake: the loader **appended** the `backends` section
  to the default table — the file must be the sole authority on "what exists"; the two failing tests
  came from the same root (a file writing only cyclone silently left fastdds/zmq enabled).
- Documentation: **docs/MO_ROUTER.md** (new: signals, config schema, strictness rules, real
  outputs, honest limits), ARCHITECTURE §Policy updated, `mo.routing.decide`/`mo.routing.probe`
  added to the MO_LOG event catalog, a cJSON row in VENDOR.md.
- Progress **50%** (12/24). Next: B-042 (wire the decision record into the real send path) or B-020 (Cyclone vendor).


## 2026-11-22 — B-070: structured logging + SIEM pipeline; C++17 baseline; B-014 closed
- **Logging (B-070 / REQ-LOG-01):** three layers — `include/momaldds/mo_log.h` (pure C API),
  `maldds/mo_log_fields.{h,c}` (**wire format**: ISO8601 UTC, syslog severity names, JSON escaping,
  RFC 5424 HEADR+SD), `maldds/mo_log_spdlog.cpp` (adapter: severity, stdout / rotating file / UDP / TCP sink,
  flush per record). SIEM queries don't break even if the adapter changes — the claim is pinned by `ctest` (DIP).
  Config via environment variables (`MO_LOG_LEVEL/FORMAT/FILE/SYSLOG/SYSLOG_PROTO/APP/HOST/FACILITY`); **logging off at startup**,
  bad values don't silence the log. Vendor: **spdlog 1.14.1 header-only** (`third_party/spdlog`, MIT, no fmt).
- **Reserved-key protection:** a caller field colliding with `ts/severity/event/app/host/pid/msg/facility`
  is dropped → no record can ever produce duplicate keys (a strict collector would reject them). Not forwarded.
- **Live verification:** `scripts/check_logging.sh` — the JSONL of a real 3-role run is
  parsed line by line (duplicate-key hook) + the UDP collector actually receives records from `[mo@32473]`.
  2 consecutive runs rc=0 (12 records / 4 events, 4 syslog records). Ports come from the OS, processes are PID-based → can run in parallel.
- **Fixed real bug:** the `mo.transport.backend.start` record was writing the URI base port as
  `bind_port`; on setups with a service map, sockets bind to `MO_ZMQ_BIND_PORT` → the operator would
  think it was listening on a port it **does not own**. Now `bind_port` = the actual socket port, `uri_port` is a separate field.
- **Honest limitation:** the vtable wrapper's view of `stats tx/rx/errors`; on ZMQ, messages flow through `mal_ctx` so it's always 0 → this alarm is not
  wired, the real counters are B-042 (a note was left in BACKLOG).
- **C++ baseline:** our sources are **C++17** (`MO_CXX_STANDARD=14|17`, a 14 gate remains open for older MSVC),
  the vendor MAL tree stays on its own `11` (`LibraryConfig.cmake` intentionally left the vendor baseline at 11).
- **B-014 closed:** the invoke demo was re-verified live (INVOKE→ACK→RESPONSE, "Consumer done."/"Provider done.").
  Finding: without `--map`, the same base port returns traffic to itself — multi-process setups have to carry a map.
- Progress **46%** (11/24). Next: B-020 (Cyclone vendor) or B-041 (policy engine).


## 2026-11-21 — B-012/B-013: backend vtable + ZMQ pubsub demo ran end to end
- **B-012:** `include/momaldds/backend_ops.h` carrier vtable (create/start/stop/destroy/
  mal_ctx/stats), the `maldds/backend_registry.c` registration and the `maldds/backend_zmq.c` ZMQ wrapper
  (`libmo_dds.a`). Backend statistics (tx/rx/errors/fallback) live in the core wrapper — they will be
  the single source for B-042's reporting.
- **Critical finding — malzmq URI mapping:** since the default mapping sends all traffic to `tcp://<uri-host>:<uri-port>`,
  processes sharing the same base port were having their traffic returned to themselves.
  Solution: `mo_backend_create_ex(..., service_map)` + a `malzmq_mapping_uri_t` bridge in the ZMQ backend —
  remote PTP port from a `"<uri><port>"` map entry, the process bind port from `MO_ZMQ_BIND_PORT`.
  (The permanent solution moves to the `mo_dds_router.json` policy file in Phase 2c.)
- **B-013:** `demo/mo_pubsub_demo` — broker/publisher/subscriber as separate processes; transport and network selection
  via configuration with `--role`, `--backend`, `--map` CLIs. **End-to-end verification:**
  the REGISTER→REGISTER_ACK, PUBLISH_REGISTER (in-transport ACK), PUBLISH→NOTIFY chain was established;
  the subscriber decoded the `testupdate` body (`firstsubkey=MY FirstSubkey`).
- **Restored:** the CNES `malactor` library (CMakeLists + `malactor_library.h` +
  the `mal_actor_t` opaque typedef; czmq 3.x uses zactor), `testarea_library.h`, the missing composite/list typedefs and prototypes
  in the testarea/com snapshot, the pubsub_app header typedefs.
- Build matrix: with-zmq and without-zmq trees + ctest 100% on both. Progress **43%**.
  Next: B-014 (invoke demo).

## 2026-11-21 — Phase 1 start: ZMQ transport vendored + malzmq built (B-010/B-011)
- **Vendor:** libzmq 4.3.5 (sha256 verified) + **czmq 3.0.2** placed under `third_party/`.
  Critical finding: CNES malzmq/maltcp uses the czmq **3.x** API (zctx/zsocket/zloop) — czmq 4.x
  removed that API; since the 3.0.8 release assets were pulled from GitHub, the v3.0.2 tag archive was used
  (detail: [third_party/czmq/UPSTREAM.md](third_party/czmq/UPSTREAM.md)).
- **Integration without editing vendor files** ([VENDOR.md](VENDOR.md) rule 5): ClangFormat no-op
  module shim (libzmq+czmq target collision), ZEROMQ_* cache short-circuit for czmq's FindZeroMQ,
  CTestCustom.cmake (czmq_selftest ignored), CMAKE_POLICY_VERSION_MINIMUM 3.5.
- **malzmq (B-011):** CMakeLists + version.h.in written; the missing `malzmq_library.h` (mal+malbinary+zmq+czmq
  includes, `byte` typedef) and the `malzmq.h` opaque typedefs restored; the transport links kept
  out of the export set via `$<BUILD_INTERFACE>` (packaging is in B-061). `libmalzmq.a` produced.
- Build matrix: the `-DMO_TRANSPORT_ZMQ=ON` tree + the default (without-zmq) tree; ctest 100% on both.
- Progress: **33%**. [BACKLOG.md](BACKLOG.md). Next: B-012 (backend vtable), B-013 (pubsub demo).

## 2026-11-21 — Phase 0 completed (except B-004)
- In-tree CMake chain set up (B-001): `simpleFind` calls guarded with `if(NOT TARGET ...)`, `LibraryConfig.cmake` include directory moved to PUBLIC BUILD_INTERFACE, links switched to PUBLIC. 3 real bugs in vendor code fixed: the `malbinary_init_encode_functions2` typo, the duplicated `malbinary_*uvarinteger*` symbols in `malsplitbinary.c` (made static), and the missing includes in the split decoder/encoder.
- Encoding roundtrip test (B-002): `test/encoding` CMakeLists + `main.c` runner + the missing `encoding_library.h` produced; `ctest` 100% green, exit 0.
- Build matrix (B-003): static/Release and shared/Debug green.
- Preset + options skeleton (B-005): `CMakePresets.json` (linux-x64 / linux-x64-shared / windows-x64 / mingw-cross), `MO_TRANSPORT_*` options, `scripts/build.{sh,ps1}`, `check_cross_mingw.sh`, `toolchain-mingw64.cmake`; the deploy tree goes under `deploy/linux-x64/` with the `lib/` convention.
- ⛔ B-004 BLOCKED: the MinGW install needs root (`sudo dnf install mingw64-gcc` — waiting on the user).
- Documentation set + tracking (B-000). Progress: **24%**. See [BACKLOG.md](BACKLOG.md).

## 2026-11-21 — Phase 0 start
- The documentation set was created and cross-linked (B-000 ✅ / REQ-DOC-01).
- Diagnosis: the in-tree build gets stuck in the `simpleFind` install-prefix bootstrap loop → B-001 (CMake guard + PUBLIC include chain) started.
- Decisions locked: static default, maltcp off on Windows, libsodium off, Cyclone-first. See [PLAN.md](PLAN.md#decisions-locked).
