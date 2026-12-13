# MO_REST — the REST JSON server (B-052)

> Parent doc: [PLAN.md](../PLAN.md) · API: [`include/momaldds/mo_maldds.h`](../include/momaldds/mo_maldds.h) (frozen facade) · Logic core: [`rest/mo_rest_core.h`](../rest/mo_rest_core.h) · HTTP layer: [`rest/mo_rest_server.h`](../rest/mo_rest_server.h) + [`rest/mo_rest_main.cpp`](../rest/mo_rest_main.cpp) · Config: [`config/mo_dds_router.json`](../config/mo_dds_router.json) · Tests: `tests/test_rest_core.cpp` · Live evidence: `scripts/check_rest.sh` · Vendored: cpp-httplib v0.70.0 (MIT) → [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)

## 1. What it is

A small JSON server that lets **anything that speaks HTTP** (NiFi, curl, a test
harness, a SIEM) push into and drain from the DDS world, and read the routing
policy + live counters. It sits on the frozen facade (`mo_maldds_*`) — no DDS
or MAL type ever crosses the wire.

Seam discipline (same as `mo_policy` vs its config adapter):

| Layer | File | Knows | Does NOT know |
|---|---|---|---|
| Logic core | `rest/mo_rest_core.{h,cpp}` | channel queues, long-poll drain, windowed stats | HTTP, config files |
| HTTP layer | `rest/mo_rest_server.cpp` | httplib routes, JSON bodies, status mapping | queues, windows |
| Glue | `rest/mo_rest_main.cpp` | CLI/env resolution, policy serialization | routing, wire format |

The core is unit-tested (`[rest][core]`, 7 cases incl. concurrent long-poll
wakeup); this doc's wire contract is proven live by `scripts/check_rest.sh`
(server on an OS-picked port, curl + python3 audit — no jq, no network beyond
loopback).

## 2. Wire contract

All bodies are JSON (`Content-Type: application/json`). Status mapping:
facade `MO_MALDDS_OK` → 200, `ERR_ARG` → 400, `ERR_FULL` → 503, else 500;
error bodies carry `{"error": "<mo_maldds status string>"}` so a NiFi failure
relationship can key on stable names.

### `POST /v1/messages`

Request: `{"channel": "<name>", "payload": "<text>"}` — enqueues + publishes.

| Status | Body | When |
|---|---|---|
| 200 | `{"status":"ok","channel":"..."}` | accepted |
| 400 | `{"error":"..."}` | malformed body, non-string field, empty channel |
| 503 | `{"error":"..."}` | channel table at capacity — retry later |

### `GET /v1/streams/{topic}/poll?timeout_ms=N`

Long poll: drains the topic's queue in publish order; if empty, **waits** up
to `timeout_ms` (0 = no wait) for the next message.

- 200 `{"channel":"...","count":N,"messages":[...]}` — `messages` may be `[]`
  when the wait timed out empty.
- 400 on a missing/empty topic. 503 on capacity pressure (same mapping).

### `GET /v1/stats`

Windowed counters snapshot (window = `reporting.stats_window_sec` from the
config, `$MO_ROUTER_WINDOW_SEC` overrides):

```json
{"window_sec":5,"tx":2,"rx":3,"errors":1,
 "channels":[{"channel":"telemetry","tx":2,"rx":3}]}
```

`tx`/`rx` count publishes/drains inside the window; `errors` counts rejected
posts. A window expires on the first stats call **after** it elapses
(report-once, then reset) — callers must not assume a fixed epoch.

### `GET /v1/policy`

The routing policy config, serialized at startup: `source` (file path, or
`default (no config at ...)` when the file is missing), `backends`
(name/enabled/supports_qos3), `rules` (area/service/operation/backend/reason;
`-1` in a triple = wildcard), `size_threshold_bytes`, `prefer_small`,
`prefer_large`, `fallback_enabled`, `error_rate_threshold`. The policy is
**not reloaded while running** — restart to pick up config changes.

## 3. Running the server

```bash
cmake --build build --target mo_rest_server
./build/rest/mo_rest_server --port 8080            # binds 127.0.0.1 by default
```

| Knob | Default | Note |
|---|---|---|
| `--port N` | 8080 | listen port |
| `--bind ADDR` | `127.0.0.1` | bind address — leave local unless you have a reason |
| `--policy PATH` | `$MO_ROUTER_CONFIG` → build-time default | same resolution order as the demos |
| `$MO_ROUTER_WINDOW_SEC` | config value | stats window override (shared with the demo) |

Config discipline is shared with the demos through **one loader**
(`mo_router_load_config`): a missing file keeps the built-in defaults (rc 0,
`source` says so); a **malformed** file is a hard error — an operator-facing
service must not silently serve a policy it could not parse. SIGINT/SIGTERM
stop the listener gracefully (exit 0). Packaging note: like the demos, the
baked default config path is absolute source-tree — packaged deployments set
`MO_ROUTER_CONFIG` (known caveat, `DEPLOY.md`).

## 4. NiFi flow (`InvokeHTTP` / `GetHTTP`)

NiFi never needs a custom processor: the two stock HTTP processors are enough.

**Ingest side** — `GetFile`/`GenerateFlowFile` → **`InvokeHTTP`**:

| Property | Value |
|---|---|
| HTTP Method | `POST` |
| Remote URL | `http://127.0.0.1:8080/v1/messages` |
| Body | `{"channel":"ingest","payload":"${file.name:toAbsolutePath()...}"}` — any FlowFile attribute/text |
| Success relationship | `Response Code 200` → continue |
| Failure relationship | `Response Code 400` → dead-letter; `Response Code 503` → retry (`Retry` on the processor) |

**Egress side** — **`GetHTTP`** (poll) → `PutFile`/log:

| Property | Value |
|---|---|
| Remote URL | `http://127.0.0.1:8080/v1/streams/ingest/poll?timeout_ms=1000` |
| Scheduler | e.g. cron(10 sec) — `timeout_ms` keeps the connection parked while the queue is empty |
| Result | `{"channel":"ingest","count":N,"messages":[...]}` — parse with `ExtractText`/`JoltTransformJSON` |

The relay pattern (NiFi A → this server → NiFi B) is exactly what
`scripts/check_rest.sh` section 3 simulates: upstream `POST /v1/messages`
(invoke) → `GET /v1/streams/ingest/poll` (get) → relay `POST` to `egress` →
egress poll sees it. Every step is plain HTTP on loopback; the NiFi flow file
is the payload.

## 5. Quick smoke (no NiFi)

```bash
curl -s -X POST -d '{"channel":"demo","payload":"hello"}' \
     http://127.0.0.1:8080/v1/messages
curl -s 'http://127.0.0.1:8080/v1/streams/demo/poll?timeout_ms=0'
curl -s http://127.0.0.1:8080/v1/stats
```

The full assertion set (order, long-poll wait, exact windowed counters, policy
serialization, 404, graceful shutdown) is `scripts/check_rest.sh` — wired into
`scripts/verify.sh` as the live REST step.
