# REQUIREMENTS — mo_dds_app

> Requirements are tied to `B-xxx` backlog IDs. Reverse index: [BACKLOG.md](BACKLOG.md) · Context: [PLAN.md](PLAN.md) · Design: [ARCHITECTURE.md](ARCHITECTURE.md)

Status codes: ⏳ TODO · 🔨 IN_PROGRESS · ✅ DONE (with evidence)

| ID | Requirement | Phase | Backlog | Status |
|---|---|---|---|---|
| REQ-DOC-01 | Cross-linked documentation set + % progress tracking | 0 | [B-000](BACKLOG.md#b-000) | ✅ |
| REQ-DOC-02 | All project documentation in English (root README + planning/setup docs + docs/ + UPSTREAM); guard tokens in English | 0 | [B-071](BACKLOG.md#b-071) | ✅ |
| REQ-BUILD-01 | `cmake --build` compiles `malutil→malattributes→mal→malbinary→malsplitbinary` in a single tree (no install-prefix bootstrap loop) | 0 | [B-001](BACKLOG.md#b-001) | ✅ |
| REQ-BUILD-02 | MAL Binary encode/decode roundtrip test runs, exit 0 | 0 | [B-002](BACKLOG.md#b-002) | ✅ |
| REQ-BUILD-03 | Static (default) and shared linking; Release+Debug | 0 | [B-003](BACKLOG.md#b-003) | ✅ |
| REQ-VEND-01 | All 3rd-party dependencies as source in the repo; the build needs no internet | 0+ | [B-010](BACKLOG.md#b-010), [B-020](BACKLOG.md#b-020), [B-030](BACKLOG.md#b-030) | ✅ |
| REQ-PORT-01 | Windows-portable sources (compat shim: sys/time.h etc.); MinGW cross-compile smoke passes | 0 | [B-004](BACKLOG.md#b-004) | ⛔ BLOCKED (root install: `sudo dnf install mingw64-gcc-c++ mingw64-libstdc++`) |
| REQ-DEP-01 | ZMQ transport module (`malzmq`) builds, implements the backend vtable | 1 | [B-011](BACKLOG.md#b-011), [B-012](BACKLOG.md#b-012) | ✅ |
| REQ-FUNC-01 | PubSub demo: 2 processes, Update/Subscribe over ZMQ | 1 | [B-013](BACKLOG.md#b-013) | ✅ |
| REQ-FUNC-02 | Invoke demo: request/invoke/response, ZMQ | 1 | [B-014](BACKLOG.md#b-014) | ✅ |
| REQ-ARCH-01 | `dds_backend_ops` vtable interface defined; backends pluggable | 1 | [B-012](BACKLOG.md#b-012) | ✅ |
| REQ-LOG-01 | Structured logging: pure C API, JSON + RFC 5424 (UDP/TCP) sinks, env config; schema locked by unit tests, delivery live-verified; SIEM query independent of the adapter | 1+ | [B-070](BACKLOG.md#b-070) | ✅ |
| REQ-TEST-01 | Unit test infrastructure: Catch2 vendor + `tests/` + ctest; pure-logic tests run in every configuration; live transport behavior in demos + evidence scripts | 1 | [B-015](BACKLOG.md#b-015) | ✅ |
| REQ-PROC-01 | Process: evidence gate (`verify.sh`) + continue-without-asking (`resume`/`advance_next`) + hourly stall check (clock derived from git) + replanning procedure | 1 | [B-016](BACKLOG.md#b-016) | ✅ |
| REQ-FUNC-03 | Cyclone DDS backend: pubsub+invoke over the same demo | 2a | [B-023](BACKLOG.md#b-023) (B-021/022 parts) | ✅ |
| REQ-FUNC-04 | Fast DDS backend (C wrapper): pubsub+invoke | 2b | [B-031](BACKLOG.md#b-031) | ✅ |
| REQ-FUNC-05 | Policy engine: size threshold + type rules + override + fallback (`config/mo_dds_router.json`) | 2c | [B-041](BACKLOG.md#b-041) | ✅ |
| REQ-REP-01 | Reporting: JSONL decision records + backend health/stats JSON window | 2c | [B-042](BACKLOG.md#b-042) | ✅ |
| REQ-FUNC-06 | Threshold calibration: small/large message benchmark | 2c | [B-043](BACKLOG.md#b-043) | ✅ |
| REQ-API-01 | Facade C API (`moMalDDS`): init/publish/subscribe/invoke/register — no DDS/MAL type leaks | 3 | [B-051](BACKLOG.md#b-051) | ✅ |
| REQ-API-02 | REST JSON server: `/v1/messages`, `/v1/streams/.../poll`, `/v1/stats`, `/v1/policy` — NiFi InvokeHTTP/GetHTTP compatible | 3 | [B-052](BACKLOG.md#b-052) | ⏳ |
| REQ-DEPLOY-01 | `deploy/<platform>/` self-contained package (include/lib/bin/config, `find_package(moMalDDS)`); zip generation | 3 | [B-061](BACKLOG.md#b-061) | ✅ |
| REQ-DEPLOY-02 | Build verified in a closed network with only a compiler (MinGW smoke on Windows, Linux native) | 3 | [B-062](BACKLOG.md#b-062) | ⏳ |
| REQ-LIC-01 | THIRD_PARTY_NOTICES.md ships in the deploy package | 3 | [B-063](BACKLOG.md#b-063) | ✅ |

## Acceptance rule
A REQ counts as DONE only when the related backlog item is marked `[x]` **with an evidence link**
(command + output/file path). No DONE without evidence.