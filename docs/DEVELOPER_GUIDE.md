# Mergen developer guide — `mo_dds_app`

> The programmer's handbook: how to build, run, test, extend and ship this stack.
> Brand name **Mergen** (see [README](../README.md#why-mergen)); technical identifiers
> (`mo_dds_app`, `mo_*`, `momaldds`, `moMalDDS`) are stable and used everywhere below.
>
> Companion docs: [ARCHITECTURE.md](../ARCHITECTURE.md) (layers, vtable, mapping) ·
> [DEPLOY.md](../DEPLOY.md) (packaging) · [VENDOR.md](../VENDOR.md) (supply chain) ·
> [AGENTS.md](../AGENTS.md) (the work protocol — this guide summarizes it, that file rules it)

## 1. Mental model

Three ideas hold the whole repo together:

1. **The CNES MAL core is vendored and immutable.** CCSDS Mission Operations semantics live
   in `ccsdsmo_malc_plusdds/` (libccsdsmo: `malutil → malattributes → mal → malbinary`).
   Nothing in this repo patches it; we add transports, routing, reporting and a facade *around* it.
2. **Transports are a C vtable, not a dependency.** `include/momaldds/backend_ops.h`
   (`mo_backend_ops_t`) is the only contract a backend must satisfy; the registry
   (`maldds/backend_registry.c`) wires whichever backends were compiled in
   (`MO_TRANSPORT_*` options). The vtable is *not* on the per-message path — messages flow
   through the CNES `mal_ctx` function pointers.
3. **Decisions are pure functions.** `mo_policy_decide()` (routing) and the REST core
   (queues/windows) do their work without sockets, clock, JSON or allocation, so they are
   unit-testable in seconds and stay stable as backends come and go.

## 2. Repository map

```
maldds/                  core library: backend registry + zmq/cyclone/fastdds backends,
                         mo_dds_core mapping (MODS/MODC), mo_policy*/mo_router* routing
                         engine, mo_log* logging, mo_maldds facade impl, gen/ (committed
                         one-time idlc artifacts — the build never runs codegen)
include/momaldds/        public headers: backend_ops.h (vtable), mo_maldds.h (frozen
                         facade), mo_policy.h, mo_router.h, mo_log.h, mo_dds_core.h, ...
demo/                    mo_pubsub_demo, mo_invoke_demo (3-process broker/publisher/
                         subscriber scenarios; transport presets only) + pthread_actor shim
tools/                   mo_router_probe (routing decision probe + SIEM record),
                         mo_bench (size sweep, BENCH.md)
rest/                    mo_rest_server — REST JSON facade (NiFi-compatible contract):
                         mo_rest_core.{h,cpp} (logic) + mo_rest_server.cpp (HTTP) + main
tests/                   Catch2 unit guards (encoding, policy, router, logging, rest,
                         tracking, vendor, notices) — registered through ctest
config/                  mo_dds_router.json (routing policy; strict schema, see §5)
scripts/                 build + guard scripts (§6) — the evidence culture lives here
third_party/             vendored sources, verbatim + UPSTREAM.md per library (§8)
ccsdsmo_malc_plusdds/    CNES vendor tree (immutable)
idl/                     MO model sources (TestArea.xml etc.)
docs/                    MO_ROUTER.md, MO_LOG.md, MO_REST.md, BENCH.md + this guide
deploy/<platform>/       self-contained package tree (include/ lib/ bin/ config/ models/)
```

## 3. Build system

Prerequisite: **compiler + CMake ≥ 3.17**. No internet, no system libraries — every
dependency is built from `third_party/` source (VENDOR.md rule: system packages are never
linked).

- C standard: **C11** core; our sources compile with `MO_CXX_STANDARD` (default **17**,
  `14` kept open for old MSVC in closed networks); the CNES vendor tree keeps its own C++11.
- Default linking: **static** (`BUILD_SHARED_LIBS=OFF`), Release.
- Header-only vendors (spdlog, Catch2, cpp-httplib) are **not** compiled via
  `add_subdirectory` — include paths only (VENDOR.md rule 6).

### Presets ([CMakePresets.json](../CMakePresets.json))

| Preset | Purpose | Configure |
|---|---|---|
| `linux-x64` | default static Release tree | `./scripts/build.sh` |
| `linux-x64-shared` | shared-library matrix (Debug) | `cmake --preset linux-x64-shared` |
| `linux-x64-cyclone` | Cyclone DDS backend (`libddsc.a`) | `cmake --preset linux-x64-cyclone` |
| `linux-x64-fastdds` | Fast DDS backend (`libfastdds.a`) | `cmake --preset linux-x64-fastdds` |
| `windows-x64` | MSVC x64 (`maltcp` off — pthread; libsodium/TLS off) | `.\scripts\build.ps1 -Preset windows-x64` |
| `mingw-cross` | MinGW cross-compile smoke (Linux → Windows COFF) | `./scripts/check_cross_mingw.sh` |

Key CMake options: `MO_TRANSPORT_ZMQ`, `MO_TRANSPORT_DDS_CYCLONE`,
`MO_TRANSPORT_DDS_FASTDDS` (all default OFF), `MO_BUILD_TESTS`, `MO_CXX_STANDARD`,
`BUILD_SHARED_LIBS`. Transport trees are additive: configure one per backend you want to
run (each preset writes to its own `build/<preset>/` tree).

## 4. Running the system

### Demos (three processes)

**ZMQ** (canonical URI base 6666; `--map` routes multi-process traffic back to the sender):

```sh
U=malzmtp://localhost:6666/pubsub_app
M="--map=$U/broker=6700 --map=$U/myconsumer=6702 --map=$U/myprovider=6704"
MO_ZMQ_BIND_PORT=6700 mo_pubsub_demo --role broker     --port 6666 $M
MO_ZMQ_BIND_PORT=6702 mo_pubsub_demo --role subscriber --port 6666 $M
MO_ZMQ_BIND_PORT=6704 mo_pubsub_demo --role publisher  --port 6666 $M
```

**Cyclone / Fast DDS** (no `--map` — DDS discovery; the `pthread_actor` shim replaces
czmq/malactor in those trees; demo sources unchanged):

```sh
D=42
MO_DDS_DOMAIN=$D mo_pubsub_demo --role broker     --backend cyclone
MO_DDS_DOMAIN=$D mo_pubsub_demo --role subscriber --backend cyclone
MO_DDS_DOMAIN=$D mo_pubsub_demo --role publisher  --backend cyclone
# invoke demo:
MO_DDS_DOMAIN=$D mo_invoke_demo --role provider  --backend cyclone
MO_DDS_DOMAIN=$D mo_invoke_demo --role consumer  --backend cyclone
```

(`--backend fastdds` needs the `MO_TRANSPORT_DDS_FASTDDS=ON` tree, e.g.
`cmake --preset linux-x64-fastdds`.)

CNES semantics to respect: the subscriber must **REGISTER before** the publisher
**PUBLISHes** — the broker NOTIFYs only registered subscribers. On exit (Ctrl-C) the
backend tx/rx/error counters print — that is the B-042 JSONL reporting at work.

### Tools

```sh
cmake --build build-zmq --target mo_router_probe
./build-zmq/tools/mo_router_probe --size 512                     # small  -> size_threshold
./build-zmq/tools/mo_router_probe --size 49152                   # large  -> size_threshold
./build-zmq/tools/mo_router_probe --size 100 --area 1 --service 2 --operation 5   # type_rule
./build-zmq/tools/mo_router_probe --size 256 --qos 3             # qos gate
./build-zmq/tools/mo_router_probe --size 256 --unhealthy cyclone:0.5   # fallback
./build-zmq/tools/mo_router_probe --backend zmq --size 100       # override
MO_LOG_FORMAT=json ./build-zmq/tools/mo_router_probe --size 49152   # SIEM record on stdout
```

Exit codes: `0` routed · `2` config/usage error · `3` policy rejected.
`tools/mo_bench` runs the size sweep behind the 8192 B default — data and recommendation
in [docs/BENCH.md](BENCH.md).

### REST server

```sh
cmake --build build --target mo_rest_server
./build/rest/mo_rest_server --port 8080          # binds 127.0.0.1 by default
```

| Knob | Default | Note |
|---|---|---|
| `--port N` | 8080 | listen port |
| `--bind ADDR` | `127.0.0.1` | leave local unless you have a reason |
| `--policy PATH` | `$MO_ROUTER_CONFIG` → build-time default | same resolution order as the demos |
| `$MO_ROUTER_WINDOW_SEC` | config value | stats window override (shared with the demos) |

Smoke test:

```sh
curl -s -X POST -d '{"channel":"demo","payload":"hello"}' http://127.0.0.1:8080/v1/messages
curl -s 'http://127.0.0.1:8080/v1/streams/demo/poll?timeout_ms=0'
curl -s http://127.0.0.1:8080/v1/stats
curl -s http://127.0.0.1:8080/v1/policy
```

Wire contract, status mapping and the NiFi `InvokeHTTP`/`GetHTTP` flows:
[docs/MO_REST.md](MO_REST.md).

## 5. Configuration & environment

One policy file — `config/mo_dds_router.json` — drives routing, reporting windows and
backend enablement. Schema, strictness rules and worked examples:
[docs/MO_ROUTER.md](MO_ROUTER.md). Load discipline: **unknown keys are ignored; a wrongly
typed known key is rejected** (the error names the key); the `backends` section *replaces*
the default table; a rule may only point at a declared backend; a malformed file is a hard
error (a missing file keeps built-in defaults and says so).

| Env var | Used by | Effect |
|---|---|---|
| `MO_ROUTER_CONFIG` | demos, REST server, router | policy file path (overrides the build-time default) |
| `MO_ROUTER_WINDOW_SEC` | demos, REST server | stats window override |
| `MO_DDS_DOMAIN` | cyclone/fastdds demos | DDS domain id |
| `MO_ZMQ_BIND_PORT` | zmq demo roles | per-process bind port |
| `MO_LOG_FORMAT` | tools, demos | `json` emits SIEM records on stdout |

## 6. Testing & evidence culture

The rule that makes this repo unusual — and the reason its claims are trustworthy:

> **"DONE" is not an opinion. It is a reproducible command.** `scripts/verify.sh` is the
> only evidence gate; a stale build tree (ctest reports "0 tests") is flagged **BAYAT** and
> does not count.

- **TDD, red first.** Guards are written before the code and seen failing (repo precedent:
  B-041 policy engine, B-020 Cyclone backend). Then bring the code to green.
- **Test hygiene.** Tests compare *content* (`std::string(...)`/`strcmp`), never pointer
  addresses — address comparison passes by accident in static builds and breaks in shared
  ones (B-015, guarded by `check_test_hygiene.sh`).
- **Live evidence beats mocks.** Routing, logging and REST have live proof scripts that run
  real processes on loopback and audit their output (`check_routing.sh`, `check_logging.sh`,
  `check_rest.sh`).

### Guard scripts

| Script | What it guards |
|---|---|
| `scripts/verify.sh [--quick]` | **evidence gate** — the only "DONE" command; stale trees are BAYAT |
| `scripts/check_tracking.sh` (`tracking`) | BACKLOG/PLAN/REQUIREMENTS record consistency: counts, `evidence:`/`next:` fields, `NEXT TASK` pointer |
| `scripts/check_test_hygiene.sh` | tests compare content, never pointer addresses (B-015) |
| `scripts/check_vendor_complete.sh` (`vendor_complete`) | every file under `third_party/` is in git; ignore rules cannot silently drop vendor source |
| `scripts/stall_check.sh` | 1-hour rule: rc=2 → stop coding, return to planning (clock derived from git `[x]` commits) |
| `scripts/check_logging.sh` | live 3-role run: JSONL parsed line-by-line + UDP syslog collector receives records |
| `scripts/check_routing.sh` | live routing evidence (`mo_router_probe` + demo scenarios) |
| `scripts/check_rest.sh` | live REST wire contract (24/24 assertions: order, long-poll, windowed counters, `/v1/policy`, 404, graceful stop) |
| `scripts/check_notices.sh` (`notices`) | every component reachable from a shipped binary has a THIRD_PARTY_NOTICES.md row + verbatim text |
| `scripts/check_cross_mingw.sh` | MinGW cross-compile smoke |
| `scripts/resume.sh` / `advance_next.sh` / `watchdog.sh` | session loop: pointer movement, replanning, timed stall checks |

### Evidence commands

```bash
bash scripts/verify.sh --quick          # full gate (quick: skips full rebuild where safe)
bash scripts/check_tracking.sh          # records consistent
bash scripts/check_vendor_complete.sh   # vendor tree complete in git
bash scripts/check_logging.sh           # SIEM pipeline live check
bash scripts/stall_check.sh             # 1-hour rule clock (rc=2 → replan)
```

### Adding a unit test

Catch2 v2 (`third_party/catch2/single_include`), one `tests/test_<area>.cpp` per concern,
registered in `tests/CMakeLists.txt`; run with `ctest --test-dir build/<preset>
--output-on-failure`. Bind the *pure* function (e.g. `mo_policy_decide`), never the JSON
adapter — a cJSON change must not be able to alter decision behavior.

## 7. Work protocol (summary)

[AGENTS.md](../AGENTS.md) is the single source of truth; the loop in one paragraph:

1. `bash scripts/resume.sh` → which task, which acceptance criteria, which first command.
2. **TDD:** write the guard/test first and see it **red**; then bring the code to green.
3. `bash scripts/verify.sh` → evidence gate. Red means the item is not DONE.
4. Update the records: BACKLOG `[x]` + `evidence:`, REQ status, CHANGELOG, affected docs.
5. `bash scripts/advance_next.sh <B-XXX> "<reason>"` → moves the NEXT TASK pointer in
   BACKLOG and PLAN together.
6. Commit `type(scope): summary (B-XXX)` — one item, at least one commit.

**The 1-hour rule:** if no item was completed within an hour, stop writing code;
`scripts/stall_check.sh` returns rc=2 → read the report, write the blocker line into PLAN.md,
split/reorder/add items, re-plan, get `verify.sh --quick` green, resume.

**Stop and ask (expensive or outside-world):** root/sudo installs · network downloads /
vendor upgrades · destructive git (history rewrite, force push, branch/tag deletion) ·
scope changes / license changes / public-API breaks · the same error unresolved after
3 attempts (report the evidence, do not paper over it).

**Do without asking (locked decisions):** static linking default, C11 + C++17, output to
`deploy/<platform>/` · vendor discipline (verbatim + UPSTREAM.md + no patches) · locked
versions (czmq 3.0.2, Cyclone 0.10.5, spdlog 1.14.1, cJSON 1.7.18, Catch2 2.13.10) ·
no idlc/Java codegen · adding tests, guards, doc sync, record fixes, incremental commits.

## 8. Vendor discipline

- **Verbatim, no patches.** `third_party/<lib>/` holds untouched upstream sources;
  `UPSTREAM.md` per library records version + sha256 + license. Inventory:
  [VENDOR.md](../VENDOR.md).
- **Integration lives outside the vendor tree:** root `CMakeLists.txt` with
  directory-scoped variables (e.g. Cyclone `BUILD_IDLC/TESTING/EXAMPLES=OFF`,
  `CMAKE_SKIP_INSTALL_RULES=ON`); fastdds in-tree deps forced ON, security/tools/tests off.
- **Every vendor file must be in git** — two real silent-drop cases were found (2026-11-22:
  an ignore pattern swallowed Cyclone's `src/core/`, czmq's own `.gitignore` swallowed a
  required source). `check_vendor_complete.sh` turns any disk↔git mismatch red; upstream
  `.gitignore`s inside vendor dirs are removed (git metadata, not source).
- **Notices ship:** `check_notices.sh` (`notices`) proves every component reachable from a
  shipped binary has a row + verbatim license text in `THIRD_PARTY_NOTICES.md`, which
  travels inside the deploy package.
- **Downloads need approval.** New third-party source or a vendor upgrade is on the
  ask-list; everything doable with the existing vendor tree is free.

## 9. Extension recipes

### Add a transport backend

1. Implement the vtable in `maldds/backend_<name>.c` (or `.cpp`): `create/start/stop/destroy/
   mal_ctx/stats` per `include/momaldds/backend_ops.h`. Keep the Topic an opaque
   `octet sequence` and reuse the MODS/MODC mapping in `mo_dds_core.c` — no second
   serialization layer, no codegen.
2. Export `const mo_backend_ops_t mo_backend_<name>_ops`, guarded by `MO_HAVE_<NAME>`.
3. Register it in `maldds/backend_registry.c` (`extern` + `g_ops[g_count++]`).
4. CMake: option `MO_TRANSPORT_<NAME>` (default OFF) linking the vendored static library;
   add a preset to `CMakePresets.json`.
5. Wire the demos (`--backend <name>` chain) and the router config (`backends.<name>`:
   `enabled`, `supports_qos3`).
6. Prove it: unit guard in `tests/` + a live evidence step wired into `verify.sh`.

### Add a REST endpoint

1. Logic in `rest/mo_rest_core.{h,cpp}` — queues, windows, drain order; it must not know
   HTTP or config files.
2. Route + JSON body in `rest/mo_rest_server.cpp`; keep the status mapping stable
   (`MO_MALDDS_OK`→200, `ERR_ARG`→400, `ERR_FULL`→503, else 500) and error bodies as
   `{"error": "<mo_maldds status string>"}` so NiFi failure relationships can key on them.
3. Extend `scripts/check_rest.sh` with live assertions; add `[rest][core]` unit cases.
4. Document the wire contract in [docs/MO_REST.md](MO_REST.md).

### Add routing policy / config keys

1. Pure decision logic in `maldds/mo_policy.c` + cases in `tests/test_policy.cpp`.
2. Config adapter in `maldds/mo_policy_config.c` following the strictness rules
   (unknown ignored, wrong type rejected naming the key, rules point only at declared
   backends, tables capped — no silent truncation).
3. Document the key in [docs/MO_ROUTER.md](MO_ROUTER.md) §3 and the config example.

### Add a guard script

`scripts/check_<topic>.sh`, wired into `ctest` (via `tests/CMakeLists.txt`) and/or
`verify.sh`; guard messages in English (docs language rule, §11); add a row to the guard
table above and to the README docs map if user-facing.

## 10. Gotchas (learned the hard way)

1. **Cyclone 0.10.5 loans:** a NULL-buffer `dds_take` sample is a reader-loan — return it
   with `dds_return_loan`, never `dds_sample_free` (double-free; CHANGELOG 2026-12-05).
2. **Fast DDS 3.6.3 pools:** a hand-written `TopicDataType` must set a **non-zero**
   `max_serialized_type_size` — the writer payload pool keys off it and returns nullptr at
   0 → null-deref in `reserve_history()`. The header's "0 for unbounded" does not hold on
   the writer side; we floor it at `MO_DDS_CHUNK_THRESHOLD` and keep `is_bounded()` false.
3. **DDS QoS:** RELIABLE + TRANSIENT_LOCAL + KEEP_ALL is mandatory — CNES writes the first
   message inside `initialize()`, *before* discovery matching; default best-effort/volatile
   silently drops the sample (B-023 root cause).
4. **Teardown order is strict:** FastDDS — writers → readers → publisher/subscriber →
   topics → participant. Demo shutdown — `mo_app_router_stop()` (flush last window, open
   sinks) → `mo_app_log_stop()` → join actors → `mo_backend_destroy()` →
   `mo_app_router_shutdown()` (release the lock) **last**. Locking a destroyed mutex is UB.
5. **Registration order:** subscriber REGISTERs before publisher PUBLISHes (CNES NOTIFY
   semantics) — demo scenarios encode this; do not "simplify" it away.
6. **Pointer comparisons in tests** pass by accident in static builds and break in shared
   ones (B-015) — always compare content.
7. **Baked config path:** the build-time default `mo_dds_router.json` path is an absolute
   source-tree path — packaged deployments must set `MO_ROUTER_CONFIG` (DEPLOY.md caveat).
8. **Chunking:** an envelope above the threshold (8192 B, `MO_DDS_CHUNK_THRESHOLD`) is
   wrapped in a 17 B **MODC** outer frame; decode branches on the magic — the v1 contract
   is preserved byte-for-byte.
9. **No codegen in the build:** the Cyclone topic descriptor `maldds/gen/mo_payload.[ch]`
   was generated once with vendored idlc 0.10.5 and committed as first-party source
   (PLAN Decision #6). The build never runs idlc/Java.
10. **Stale trees are fake evidence:** a build tree without test registration makes ctest
    say "0 tests"; `verify.sh --quick` writes that as **STALE/BAYAT** and does not count it.

## 11. Documentation rules

- **All project documentation is in English** (REQ-DOC-02 / B-071): root README + planning
  docs + `docs/` + vendor `UPSTREAM.md`; guard tokens in English too.
- The sweep (historical token citations and verbatim license/attribution quotes excepted —
  e.g. copyright-holder names in `THIRD_PARTY_NOTICES.md` and foonathan_memory's
  `UPSTREAM.md`; the command line below is itself such a citation, as the previous README's was):

  ```bash
  grep -nP '[çğıöşüÇĞİÖŞÜ]' *.md docs/*.md third_party/*/UPSTREAM.md
  ```

- **Records are part of the docs:** BACKLOG `[x]` + `evidence:`, REQUIREMENTS status,
  CHANGELOG entry, PLAN decisions — `check_tracking.sh` makes any contradiction red, and
  `advance_next.sh` moves the NEXT TASK pointer in BACKLOG and PLAN together.

## 12. Packaging & deployment

```bash
./scripts/package.sh                        # preset linux-x64 → deploy/mo_maldds-<ver>-linux-x64.zip
./scripts/package.sh linux-x64-cyclone      # any preset from CMakePresets.json
```

```powershell
.\scripts\build.ps1 -Preset windows-x64     # → deploy\windows-x64\
.\scripts\package.ps1                       # + zip
```

The zip root **is** the deploy tree (`include/ lib/ bin/ config/ models/` +
`THIRD_PARTY_NOTICES.md` + per-OS READMEs), so an unzip into an empty dir yields it
directly and `find_package(moMalDDS REQUIRED PATHS <dir>/lib/cmake)` works as documented.
`bin/` carries `mo_rest_server` always; demo executables only in transport presets (the
plain tree has no transport to run them on). Full consumer integration (find_package,
drop-in, NiFi) and the verification checklist: [DEPLOY.md](../DEPLOY.md).