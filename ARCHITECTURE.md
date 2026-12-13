# ARCHITECTURE — mo_dds_app

> Parent doc: [PLAN.md](PLAN.md) · Requirements: [REQUIREMENTS.md](REQUIREMENTS.md) · Vendor: [VENDOR.md](VENDOR.md)

## Layers
```
┌────────────────────────────────────────────────┐
│ Phase 3: REST JSON server / facade lib (moMalDDS)│
├────────────────────────────────────────────────┤
│ maldds_core (transport-independent)             │
│  • mal_message ⇄ payload serialization          │
│  • Policy/Router engine                         │
│  • Reporting (JSONL + stats)                    │
├─────────────────┬──────────────┬───────────────┤
│ malzmq (vtable) │ maldds_cyclone│ maldds_fastdds│
│ (vendor libzmq) │ (vendor cdds) │ (vendor fastdds)
└─────────────────┴──────────────┴───────────────┘
        CNES core: malutil → malattributes → mal → malbinary
```

**Phase 2a status (2026-12-06): DONE ✅** — the Cyclone backend carries data (B-021 ✅),
the mapping is verified up to large chunked payloads (B-022 ✅) and **the pubsub+invoke demos
run the same scenario over Cyclone** (B-023 ✅ — REQ-FUNC-03):
`maldds/backend_cyclone.c` vtable is in the registry (`MO_TRANSPORT_DDS_CYCLONE=ON` →
`libddsc.a`). The Topic is an opaque `octet sequence`; the descriptor is a one-time idlc
artifact (`maldds/gen/` — the build never runs codegen, PLAN Decisions #6). The MAL
header+body is mapped to the payload with the `maldds/mo_dds_core.c` v1 envelope
("MODS" + version + malbinary); an envelope exceeding the threshold (8192 B,
`MO_DDS_CHUNK_THRESHOLD`) is wrapped in a **MODC outer frame**
(17 B header + v1 bytes; chunks are contiguous slices; decode branches on the magic —
the v1 contract is preserved byte-for-byte). No DDS-XTypes/Java dependency and no second
serialization layer. **Cyclone 0.10.5 rule:**
a NULL-buffer `dds_take` sample is a reader-loan — return it with `dds_return_loan`,
never `dds_sample_free` (double-free; evidence: CHANGELOG 2026-12-05). Detail:
[third_party/cyclonedds/UPSTREAM.md](third_party/cyclonedds/UPSTREAM.md).

**Phase 2b status (2026-12-13): DONE ✅** — the FastDDS backend carries data (B-031 ✅ —
REQ-FUNC-04): `maldds/backend_fastdds.cpp` implements the same vtable over the vendored
Fast DDS 3.6.3 C++ API (`MO_TRANSPORT_DDS_FASTDDS=ON` → `libfastdds.a`), registered in
`backend_registry.c`. Same opaque `octet sequence` Topic + MODS/MODC mapping (no second
serialization layer), same QoS as Cyclone (RELIABLE + TRANSIENT_LOCAL + KEEP_ALL), and the
pubsub+invoke demos run the same scenario over `--backend fastdds` with the B-013/B-014
outputs reproduced verbatim. **Fast DDS 3.6.3 rule (found via a demo segfault):** a
hand-written `TopicDataType` must set a NON-ZERO `max_serialized_type_size` — the writer
payload pool keys off it (`payload_initial_size`) and `TopicPayloadPool::get()` returns
nullptr at 0 → null-deref in `reserve_history()`; the header doc's "0 for unbounded fields"
does not hold on the writer side. We use `MO_DDS_CHUNK_THRESHOLD` as the floor and keep
`is_bounded()` false (oversized samples grow via PREALLOCATED_WITH_REALLOC). Teardown is
strict: writers → readers → publisher/subscriber → topics → participant. Detail:
[third_party/fastdds/UPSTREAM.md](third_party/fastdds/UPSTREAM.md).

## Backend vtable (B-012 — `include/momaldds/backend_ops.h`, implemented)
```c
typedef struct mo_backend_ops {
    const char *name;   /* "zmq" | "cyclone" | "fastdds" */
    int  (*create)(mo_backend_t*, const char *host, const char *port,
                   mo_service_map_t service_map); /* not bound yet */
    int  (*start)(mo_backend_t*);                 /* bind; may block (zloop) */
    int  (*stop)(mo_backend_t*);
    void (*destroy)(mo_backend_t*);
    mal_ctx_t *(*mal_ctx)(mo_backend_t*);         /* wired CNES binding */
    int  (*stats)(mo_backend_t*, mo_backend_stats_t*);   /* REQ-REP-01 (optional) */
} mo_backend_ops_t;
```
- The CNES `mal_binding` API (pubsub/invoke services) stays on the core side; the vtable is only the **transport selection/lifecycle/metrics** contract. Message paths flow through mal_ctx with CNES function pointers — the vtable is not on the per-message path.
- ZMQ is the first backend: `maldds/backend_zmq.c` wraps the existing `malzmq` ctx/header structure.
- **service_map (B-012):** `mo_backend_create_ex(..., "map with <uri><port>" entries)`;
  malzmq's default URI→socket mapping routes multi-process traffic back to the sender
  (single-port assumption). The ZMQ backend resolves this map through the
  `malzmq_mapping_uri_t` bridge; the process bind port is `MO_ZMQ_BIND_PORT`. In Phase 2c
  `mo_dds_router.json` will replace this option.

## Demo (B-013 — `demo/mo_pubsub_demo`; B-023/B-031 — Cyclone/FastDDS variants)
Three separate processes (broker 6700 / subscriber 6702 / publisher 6704, canonical URI base 6666):
```sh
U=malzmtp://localhost:6666/pubsub_app; M="--map=$U/broker=6700 --map=$U/myconsumer=6702 --map=$U/myprovider=6704"
MO_ZMQ_BIND_PORT=6700 mo_pubsub_demo --role broker     --port 6666 $M
MO_ZMQ_BIND_PORT=6702 mo_pubsub_demo --role subscriber --port 6666 $M
MO_ZMQ_BIND_PORT=6704 mo_pubsub_demo --role publisher  --port 6666 $M
```
**Cyclone variant (B-023 ✅):** `--backend cyclone` + `MO_DDS_DOMAIN=<id>`; `--map` is
not needed (DDS does its own discovery). The actors run on pthread via the
`demo/pthread_actor` shim (no czmq/malactor in the cyclone tree; demo sources unchanged):
```sh
D=42
MO_DDS_DOMAIN=$D mo_pubsub_demo --role broker     --backend cyclone
MO_DDS_DOMAIN=$D mo_pubsub_demo --role subscriber --backend cyclone
MO_DDS_DOMAIN=$D mo_pubsub_demo --role publisher  --backend cyclone
# invoke: MO_DDS_DOMAIN=$D mo_invoke_demo --role provider|consumer --backend cyclone
```
**FastDDS variant (B-031 ✅):** same commands with `--backend fastdds` (needs the
`MO_TRANSPORT_DDS_FASTDDS=ON` tree, e.g. `cmake --preset linux-x64-fastdds`); the pthread
actor shim applies there too (no czmq in that tree). `fastdds` is also in the default
backend chain (zmq→cyclone→fastdds) of both demo mains.
CNES semantics: the subscriber must REGISTER before the publisher PUBLISHes — the broker
NOTIFYs only registered subscribers. QoS: RELIABLE + TRANSIENT_LOCAL + KEEP_ALL
(`backend_cyclone.c`) — CNES writes the first message inside initialize(), BEFORE discovery
matching; with the default best-effort/volatile the sample is silently dropped (B-023
root cause). On exit (Ctrl-C) the backend tx/rx/error counters are printed → example of
the B-042 JSONL reporting.

## Policy Engine (Phase 2c)
> Status: **B-041/B-042 done** (see [BACKLOG.md](BACKLOG.md)).
Decision signals (priority order): **explicit override → type rule (area/service/operation) → size threshold (default 8192 B) → QoS constraint → health/fallback**.
Implementation: `include/momaldds/mo_policy.h` + `maldds/mo_policy.c` (pure logic, tested) + `maldds/mo_policy_config.c` (cJSON adapter) + `tools/mo_router_probe` (inspection tool). Detail and real outputs: **[docs/MO_ROUTER.md](docs/MO_ROUTER.md)**.
Config `config/mo_dds_router.json`:
```json
{
  "backends": { "cyclone": {"enabled": true, "domain": 0, "supports_qos3": false},
                "fastdds": {"enabled": true, "domain": 0, "supports_qos3": true},
                "zmq":     {"enabled": true, "supports_qos3": true} },
  "default_policy": { "size_threshold_bytes": 8192,
                      "prefer_small": "cyclone", "prefer_large": "fastdds" },
  "type_rules": [ { "match": {"area":1,"service":2,"operation":5},
                    "backend": "fastdds", "reason": "pdu-bind-large-blob" } ],
  "fallback": { "enabled": true, "error_rate_threshold": 0.1, "window_sec": 10 },
  "reporting": { "log_file": "mo_routing.jsonl", "stats_window_sec": 5 }
}
```
Strictness rules: unknown keys are ignored; a wrongly typed known key is **rejected** (the message names the key); the `backends` section **replaces** the default table; a rule may only point at a defined backend; tables are not truncated. `override_backend="auto"` = no preference (for HTTP/JSON calls).
**Known limit:** Cyclone and FastDDS discovery planes are separate; automatic selection is in-application routing — the other ends either listen on both transports or a bridge node is set up. Documented as item 1 of the fallback design. ~~Also decision ≠ record~~ **delivered in B-042:** the decision (`mo.routing.decide`) and the window summary (`mo.routing.stats`) are produced on the real send path of the demo processes; runtime wiring and live evidence: [docs/MO_ROUTER.md §5](docs/MO_ROUTER.md#5-runtime-wiring-b-042) (`scripts/check_routing.sh`).

## Reporting schema (REQ-REP-01)
Decision record (JSONL, 1 line per message):
```json
{"ts":"...","msg_id":8291,"interaction":"PUBSUB","service":"MtcDmOperator.PDU-BIND",
 "size_bytes":49152,"backend":"fastdds","decision":"size_threshold","latency_us":412,"status":"ok"}
```
Backend summary (windowed, `stats_window_sec`):
```json
{"ts":"...","backend":"cyclone","state":"healthy","tx":10234,"rx":871,"errors":0,
 "p50_us":95,"p99_us":310,"fallback_events":2}
```

## Directory layout (target)
`third_party/` (all 3P sources + `compat/` MSVC shim) · `ccsdsmo_malc_plusdds/` (CNES vendor) · `maldds/` (core+backends) · `include/momaldds/` (public) · `config/` · `scripts/` · `deploy/<platform>/` (output, gitignored) — detail: [DEPLOY.md](DEPLOY.md)
