<div align="center">

<img src="assets/mergen-emblem.svg" alt="Mergen emblem" width="150"/>

# Mergen

**CCSDS Mission Operations over pluggable DDS transports**

*One message bus, three carriers, zero excuses — a mission-operations stack that builds
in a closed network with nothing but a compiler.*

[![C++](https://img.shields.io/badge/C%2B%2B-17%20%7C%20C11-00599C?logo=cplusplus&logoColor=white)]()
[![CMake](https://img.shields.io/badge/CMake-3.17%2B-064F8C?logo=cmake&logoColor=white)]()
[![Transports](https://img.shields.io/badge/transports-ZMQ%20%7C%20Cyclone%20%7C%20FastDDS-2B8CBE)]()
[![Linking](https://img.shields.io/badge/linking-static-lightgrey)]()
[![Build](https://img.shields.io/badge/build-closed--network-success)]()
[![Deps](https://img.shields.io/badge/deps-vendored%20verbatim-informational)]()
[![Docs](https://img.shields.io/badge/docs-English-blue)]()

[Quick start](#quick-start) · [REST API](#rest-api) · [Architecture](#architecture) · [Developer guide](docs/DEVELOPER_GUIDE.md) · [Deploy](DEPLOY.md)

</div>

---

`mo_dds_app` (brand: **Mergen**) is a mission-operations messaging stack built on the vendored
CNES libccsdsmo (MAL) implementation of the CCSDS Mission Operations specification. It routes
every message across **pluggable transport backends — ZMQ, Cyclone DDS, Fast DDS** — using a pure
decision engine (size, type, QoS, backend health), reports every decision as JSONL/SIEM records,
and exposes the whole world through a NiFi-compatible **REST facade**. No DDS type or MAL object
ever crosses the wire.

| | |
|---|---|
| 🔌 **Pluggable transports** | One C vtable (`mo_backend_ops_t`); backends register at runtime, the core never changes |
| 🧭 **Automatic routing** | Pure decision function: override → type rule → size threshold → QoS → health fallback |
| 🔒 **Closed-network build** | Every dependency vendored verbatim under `third_party/` — clone + compiler is the whole contract |
| 📦 **Static by default** | One self-contained tree per platform under `deploy/<platform>/` (include/ lib/ bin/ config/) |
| 🧾 **SIEM-ready reporting** | JSONL decision records + windowed stats (`mo.routing.decide` / `mo.routing.stats`), UDP syslog compatible |
| 🌐 **REST facade** | `POST /v1/messages`, long-poll drain, windowed counters, live policy — stock NiFi `InvokeHTTP`/`GetHTTP` only |
| ✅ **Evidence-gated** | "DONE" is a reproducible command (`scripts/verify.sh`), not an opinion; stale build trees do not count |

## Quick start

Prerequisite: **compiler + CMake ≥ 3.17**. No internet access needed, no system libraries linked.

```bash
./scripts/build.sh                 # default tree (no transports) → build/ + ctest
cmake --preset linux-x64-cyclone   # Cyclone DDS backend (libddsc.a)
cmake --build --preset linux-x64-cyclone -j
ctest --test-dir build/linux-x64-cyclone --output-on-failure
```

### Build presets ([CMakePresets.json](CMakePresets.json))

| Preset | Purpose |
|---|---|
| `linux-x64` | default static Release tree |
| `linux-x64-shared` | shared-library matrix (Debug) |
| `linux-x64-cyclone` | Cyclone DDS backend (`libddsc.a`) |
| `linux-x64-fastdds` | Fast DDS backend (`libfastdds.a`) |
| `windows-x64` | MSVC x64 (`maltcp` off — pthread; libsodium/TLS off) |
| `mingw-cross` | MinGW cross-compile smoke (Linux host → Windows target) |

Key options: `MO_TRANSPORT_ZMQ`, `MO_TRANSPORT_DDS_CYCLONE`, `MO_TRANSPORT_DDS_FASTDDS`,
`MO_CXX_STANDARD=14|17` (default 17; the CNES vendor tree keeps its own C++11).

### Talk to it in 30 seconds

```bash
cmake --build build --target mo_rest_server
./build/rest/mo_rest_server --port 8080 &

curl -s -X POST -d '{"channel":"demo","payload":"hello"}' http://127.0.0.1:8080/v1/messages
curl -s 'http://127.0.0.1:8080/v1/streams/demo/poll?timeout_ms=0'
curl -s http://127.0.0.1:8080/v1/stats
```

The three-process pubsub demo (broker / publisher / subscriber) runs the same scenario over
every backend — exact commands in the [developer guide](docs/DEVELOPER_GUIDE.md#4-running-the-system)
and [ARCHITECTURE.md](ARCHITECTURE.md).

## Transports

| Backend | Vendored library | Version | License | Notes |
|---|---|---|---|---|
| `zmq` | libzmq + czmq | 4.3.5 / 3.0.2 | MPL-2.0 | CNES `malzmq` binding, the reference backend |
| `cyclone` | Eclipse Cyclone DDS | 0.10.5 | EPL-2.0 | RELIABLE + TRANSIENT_LOCAL + KEEP_ALL; opaque `octet sequence` topic |
| `fastdds` | eProsima Fast DDS | 3.6.3 | Apache-2.0 | same vtable, same mapping, same QoS |

All three carry the same MODS/MODC payload envelope (chunking above the 8192 B threshold) —
one serialization layer, no DDS-XTypes, no Java codegen in the build.

## REST API

A small JSON server (vendored cpp-httplib) so **anything that speaks HTTP** — NiFi, curl, a
SIEM — can push into and drain from the DDS world. Full wire contract:
[docs/MO_REST.md](docs/MO_REST.md).

| Endpoint | Method | Purpose |
|---|---|---|
| `/v1/messages` | `POST` | enqueue + publish `{"channel": "...", "payload": "..."}` |
| `/v1/streams/{topic}/poll?timeout_ms=N` | `GET` | long-poll drain in publish order (waits when empty) |
| `/v1/stats` | `GET` | windowed `tx`/`rx`/`errors` counters per channel |
| `/v1/policy` | `GET` | the live routing policy, serialized |

Status mapping is stable for NiFi failure relationships: `200` accepted · `400` bad body ·
`503` at capacity (retry later) · error bodies carry `{"error": "<mo_maldds status>"}`.

## Architecture

```mermaid
flowchart TB
    subgraph app["Applications"]
        REST["mo_rest_server<br/>REST JSON facade (NiFi / curl / SIEM)"]
        TOOLS["demos & tools<br/>pubsub · invoke · router probe · bench"]
    end
    subgraph core["maldds_core — transport-independent"]
        MAP["mo_dds_core<br/>MAL <-> payload mapping (MODS / MODC)"]
        POL["mo_policy / mo_router<br/>pure routing decision engine"]
        LOG["mo_log<br/>JSONL records + windowed stats"]
    end
    subgraph be["Transport backends — one C vtable"]
        ZMQ["zmq<br/>libzmq 4.3.5"]
        CYC["cyclone<br/>Cyclone DDS 0.10.5"]
        FAST["fastdds<br/>Fast DDS 3.6.3"]
    end
    CNES["CNES libccsdsmo (MAL)<br/>malutil -> malattributes -> mal -> malbinary"]
    REST --> core
    TOOLS --> core
    core --> be
    be --> CNES
```

### Routing: one pure function decides every message

```mermaid
flowchart LR
    MSG(["message"]) --> OVR{"override_backend<br/>set & available?"}
    OVR -- yes --> USE(["use it"])
    OVR -- no --> TYPE{"type rule match?<br/>area / service / operation"}
    TYPE -- yes --> USE
    TYPE -- no --> SIZE{"size <= threshold?<br/>(default 8192 B, inclusive)"}
    SIZE -- small --> SMALL["prefer_small"]
    SIZE -- large --> LARGE["prefer_large"]
    SMALL --> QOS{"QoS 3 and<br/>backend can ack?"}
    LARGE --> QOS
    QOS -- yes --> USE
    QOS -- no --> FB{"fallback enabled and<br/>backend unhealthy?"}
    FB -- yes --> ALT(["opposite preference,<br/>then first available"])
    FB -- no --> REJ(["rejected —<br/>no silent downgrade"])
```

The decision is a pure function (no sockets, no clock, no JSON) so it is locked with unit
tests in seconds and never changes as backends come and go. Policy and config schema:
[docs/MO_ROUTER.md](docs/MO_ROUTER.md); inspection tool: `tools/mo_router_probe`.

## Documentation

**Start here**

- [Developer guide](docs/DEVELOPER_GUIDE.md) — build, run, test, extend: the programmer's handbook
- [ARCHITECTURE.md](ARCHITECTURE.md) — layers, vtable, mapping, known limits
- [DEPLOY.md](DEPLOY.md) — packaging and deployment

**Operations**

- [docs/MO_REST.md](docs/MO_REST.md) — REST wire contract + NiFi flows
- [docs/MO_ROUTER.md](docs/MO_ROUTER.md) — routing policy, config schema, live evidence
- [docs/MO_LOG.md](docs/MO_LOG.md) — logging / SIEM record catalog
- [docs/BENCH.md](docs/BENCH.md) — size-sweep benchmark & threshold calibration

**Planning & records**

- [PLAN.md](PLAN.md) · [BACKLOG.md](BACKLOG.md) · [REQUIREMENTS.md](REQUIREMENTS.md) · [CHANGELOG.md](CHANGELOG.md)
- [AGENTS.md](AGENTS.md) — the work protocol (evidence gate, 1-hour rule)

**Supply chain**

- [VENDOR.md](VENDOR.md) — vendored inventory (versions, licenses, sha256)
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) — ships inside the deploy package

## Built with discipline

Every claim in this README is guarded by a script: `scripts/verify.sh` is the only "DONE"
command, `check_tracking.sh` keeps the records consistent, `check_vendor_complete.sh` makes a
silent vendor drop impossible, and the Turkish-character sweep keeps all documentation in
English. The full guard table and the workflow live in the
[developer guide](docs/DEVELOPER_GUIDE.md#6-testing--evidence-culture).

## Why "Mergen"?

*Mergen* is one of those rare words that refuses to separate knowing from doing: in Mongolian
it means *wise* and *sharpshooter* in the same breath, and still titles both the champion
archers and the scholar-lamas of the steppe. In Buryat tradition, Khukhudey Mergen — an
earthly hunter taken alive into heaven *because he never missed* — became a god of the
thunder; the Merkit took their name from the word, *the wise ones*.

This stack is that archer. Every message arrives as an arrow let fly; the pure routing engine
reads the wind — size, type, QoS, backend health — and looses it at the right carrier, ZMQ,
Cyclone or Fast DDS. No shot misses its mark, and every shot is written to the JSONL/SIEM
ledger so the aim can be audited. The emblem is the bow, the arrow and the node it is aimed
at; **Mergen is the brand**, while the identifiers (`mo_dds_app`, `mo_*`, `momaldds`) stay as
they are.

## Credits

- [CNES libccsdsmo](https://github.com/cnes) — the MAL implementation of CCSDS Mission Operations (MIT)
- [ZeroMQ](https://zeromq.org) · [czmq](https://czmq.zeromq.org) (MPL-2.0) · [Eclipse Cyclone DDS](https://projects.eclipse.org/projects/iot.cyclonedds) (EPL-2.0) · [eProsima Fast DDS](https://fast-dds.eprosima.com) (Apache-2.0)
- [spdlog](https://github.com/gabime/spdlog) (MIT) · [cJSON](https://github.com/DaveGamble/cJSON) (MIT) · [cpp-httplib](https://github.com/yhirose/cpp-httplib) (MIT) · [Catch2](https://github.com/catchorg/Catch2) (BSL-1.0)

Exact versions, sha256s and license compilation: [VENDOR.md](VENDOR.md) and
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).