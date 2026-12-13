# mo_dds_app — CCSDS Mission Operations over pluggable DDS transports

Pluggable transport backends (**ZMQ → Cyclone DDS → Fast DDS**) on top of the vendored
CNES libccsdsmo (MAL) stack: size/type-based automatic routing, JSONL reporting and a
facade/REST API. Everything builds in a **closed network with only a compiler** — all
third-party sources live under `third_party/` (see [VENDOR.md](VENDOR.md)).

> **Docs map:** [PLAN.md](PLAN.md) (phases, decisions) · [BACKLOG.md](BACKLOG.md) (single source of truth for "next task") ·
> [REQUIREMENTS.md](REQUIREMENTS.md) · [ARCHITECTURE.md](ARCHITECTURE.md) · [DEPLOY.md](DEPLOY.md) ·
> [docs/MO_ROUTER.md](docs/MO_ROUTER.md) (routing policy) · [docs/MO_LOG.md](docs/MO_LOG.md) (log/SIEM catalog) ·
> [docs/MO_REST.md](docs/MO_REST.md) (REST wire contract) · [docs/BENCH.md](docs/BENCH.md) (threshold calibration) ·
> [CHANGELOG.md](CHANGELOG.md) · [AGENTS.md](AGENTS.md) (work protocol)

## Quick start

```bash
bash scripts/resume.sh        # session entry point: git state + next task + evidence command
./scripts/build.sh            # default tree (no transports) → build/ + ctest
cmake -S . -B build-zmq      -DMO_TRANSPORT_ZMQ=ON          && cmake --build build-zmq -j && (cd build-zmq && ctest)
cmake -S . -B build-cyclone -DMO_TRANSPORT_DDS_CYCLONE=ON  && cmake --build build-cyclone -j && (cd build-cyclone && ctest)
```

Prerequisite: **compiler + CMake ≥ 3.17**. No internet access needed.
C standard: C11 core / our sources `MO_CXX_STANDARD` (default **17**; 14 kept open for old MSVC).
Default linking: **static** (`BUILD_SHARED_LIBS=OFF`), Release.

### Build matrix / presets ([CMakePresets.json](CMakePresets.json))

| Preset | Purpose |
|---|---|
| `linux-x64` | default static Release tree |
| `linux-x64-shared` | shared-library matrix |
| `linux-x64-cyclone` | Cyclone DDS backend (`libddsc.a`) |
| `windows-x64` | MSVC x64 (`maltcp` off — pthread; libsodium/TLS off) |
| `mingw-cross` | MinGW cross (needs the `mingw64-gcc-c++` package — B-004 ✅ closed 2026-12-13, smoke PASS) |

Key options: `MO_TRANSPORT_ZMQ`, `MO_TRANSPORT_DDS_CYCLONE`, `MO_TRANSPORT_DDS_FASTDDS`,
`MO_CXX_STANDARD=14|17`.

## Repository layout

```
maldds/          core library: backend registry + zmq/cyclone backends, mo_dds_core mapping,
                 mo_log* logging, mo_policy* routing engine, gen/ (one-time idlc artifacts)
include/momaldds/ public headers (backend_ops.h vtable, mo_log.h, mo_policy.h, ...)
demo/            mo_pubsub_demo, mo_invoke_demo (broker/publisher/subscriber processes;
                 transport presets only)
tools/           mo_router_probe, mo_bench (routing decision probe + SIEM record, size sweep)
rest/            mo_rest_server — REST JSON facade (B-052; NiFi-compatible wire contract)
tests/           Catch2 unit guards (encoding, policy, router, logging, rest, tracking, vendor, notices)
config/          mo_dds_router.json (routing policy)
scripts/         build + guard scripts (see below)
third_party/     vendored sources, verbatim + UPSTREAM.md (libzmq, czmq, cyclonedds, fastdds, cpp-httplib, ...)
docs/            MO_ROUTER.md, MO_LOG.md, MO_REST.md, BENCH.md
deploy/<platform>/  self-contained package tree (include/ lib/ bin/ config/ models/)
```

## Guard scripts (all wired into `ctest` where noted)

| Script | What it guards |
|---|---|
| `scripts/verify.sh [--quick]` | **evidence gate** — the only "DONE" command; stale build trees are reported as BAYAT, not evidence |
| `scripts/check_tracking.sh` (`tracking`) | BACKLOG/PLAN/REQUIREMENTS record consistency: counts, `evidence:`/`next:` fields, pointer (`NEXT TASK`) |
| `scripts/check_test_hygiene.sh` | tests must compare content (`std::string(...)`/`strcmp`), never pointer addresses (B-015) |
| `scripts/check_vendor_complete.sh` (`vendor_complete`) | every file under `third_party/` is in git; ignore rules cannot silently drop vendor source |
| `scripts/stall_check.sh` | 1-hour rule: rc=2 → stop coding, return to planning (clock derived from git `[x]` commits) |
| `scripts/check_logging.sh` | live 3-role run: JSONL parsed line-by-line + UDP syslog collector receives records |
| `scripts/check_routing.sh` | live routing evidence (`mo_router_probe` scenarios) |
| `scripts/check_rest.sh` | live REST wire contract (24/24 assertions: publish order, long-poll, windowed counters, `/v1/policy`, 404, graceful stop) |
| `scripts/check_notices.sh` (`notices`) | every component that can reach a shipped binary has a THIRD_PARTY_NOTICES.md row + verbatim text |
| `scripts/check_cross_mingw.sh` | MinGW cross-compile smoke |
| `scripts/resume.sh` / `advance_next.sh` / `watchdog.sh` | session loop: pointer movement, replanning, timed stall checks |

## Evidence commands (reproducible "DONE")

```bash
bash scripts/verify.sh --quick          # full gate (quick: skips full rebuild where safe)
bash scripts/check_tracking.sh          # records consistent
bash scripts/check_vendor_complete.sh   # vendor tree complete in git
bash scripts/check_logging.sh           # SIEM pipeline live check
bash scripts/stall_check.sh             # 1-hour rule clock (rc=2 → replan)
```

Turkish-character sweep (docs must stay English; historical token citations and
verbatim license/attribution quotes excepted — e.g. the copyright-holder names
in THIRD_PARTY_NOTICES.md and foonathan_memory's UPSTREAM.md):

```bash
grep -nP '[çğıöşüÇĞİÖŞÜ]' *.md docs/*.md third_party/*/UPSTREAM.md
```

## Licensing / vendor discipline

Third-party sources are vendored **verbatim**: no patches, `third_party/<lib>/UPSTREAM.md`
records version + sha256 + license. Inventory: [VENDOR.md](VENDOR.md)
(libzmq 4.3.5 MPL-2.0 · czmq 3.0.2 MPL-2.0 · Cyclone DDS 0.10.5 EPL-2.0 · spdlog 1.14.1 MIT ·
cJSON 1.7.18 MIT · Catch2 2.13.10 Boost-1.0). License compilation: ships in the deploy
package as `THIRD_PARTY_NOTICES.md` (B-063 ✅, guarded by ctest `notices`).