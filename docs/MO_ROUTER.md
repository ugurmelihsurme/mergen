# MO_ROUTER — routing policy (B-041) + reporting (B-042)

> Parent doc: [PLAN.md](../PLAN.md) · Architecture: [ARCHITECTURE.md](../ARCHITECTURE.md#policy-engine-phase-2c) · API: [`include/momaldds/mo_policy.h`](../include/momaldds/mo_policy.h) + [`include/momaldds/mo_router.h`](../include/momaldds/mo_router.h) · Config: [`config/mo_dds_router.json`](../config/mo_dds_router.json) · Tests: `tests/test_policy.cpp`, `tests/test_policy_config.cpp`, `tests/test_router.cpp` · Tool: `tools/mo_router_probe` · Live evidence: `scripts/check_routing.sh`

## 1. Why a pure function

`mo_policy_decide()` decides **which carrier** a message goes on; it does not carry the message.
Input: config + request + health snapshot. Output: backend name + decision id + reason.
No sockets, no clock, no JSON, no allocation — which is why the decision behavior can be
locked with `ctest` in seconds and **does not change** as backends (ZMQ/Cyclone/FastDDS) arrive.

Config loading is a separate adapter (`maldds/mo_policy_config.c` + cJSON). A change to cJSON
cannot affect decision behavior: tests bind `mo_policy_decide`, not JSON.

## 2. Decision signals (priority order)

| # | `decision` | When | Note |
|---|---|---|---|
| 1 | `override` | The request carries `override_backend` and that backend is available | Emergency escape hatch. `"auto"` = no preference (for HTTP/JSON calls). |
| 2 | `type_rule` | The **first** rule matching the area/service/operation triple | The rule's `reason` is carried into the decision record. |
| 3 | `size_threshold` | `size_bytes <= threshold` → `prefer_small`, above → `prefer_large` | Threshold is **inclusive**: 8192 B is still "small". |
| 4 | `qos` | `qos_level >= 3` (acknowledged interaction) and the selected backend cannot ack | If no capable backend exists the message is **rejected** — QoS is not silently downgraded. |
| 5 | `fallback` | The selected backend is disabled or unhealthy (fallback on) | First the opposite size preference, then the first available backend in the table. `fell_back=1`. |
| — | `unavailable` | No backend can be used | `backend=""`, return `-1`. No fabrication. |

Availability depends on a single load:

- A backend with `enabled=0` is never selected at **any** step (config is the truth).
- Health changes routing only while `fallback.enabled=1`. A backend with no health
  record counts as healthy (a missing report must not stop the whole router).
- `healthy=0` **or** `error_rate >= error_rate_threshold` → unhealthy (threshold inclusive).

## 3. Config file

`config/mo_dds_router.json` — schema:

| Key | Type | Meaning |
|---|---|---|
| `backends.<name>.enabled` | bool (default `true`) | A disabled backend is never routed to |
| `backends.<name>.supports_qos3` | bool (default `false`) | Can carry QoS 3 (ack) |
| `backends.<name>.domain` | number | Backend-specific, policy ignores it |
| `default_policy.size_threshold_bytes` | positive integer | Default 8192 |
| `default_policy.prefer_small` / `prefer_large` | name | Default `cyclone` / `fastdds` |
| `type_rules[].match.{area,service,operation}` | integer, missing = wildcard | `-1` is also a wildcard |
| `type_rules[].backend` | name | **Must be declared in `backends`** |
| `type_rules[].reason` | text | Carried into the decision record (truncated to 48 chars) |
| `fallback.enabled` | bool | Re-routing due to health |
| `fallback.error_rate_threshold` | 0..1 | Unhealthiness threshold |
| `fallback.window_sec`, `reporting.*` | — | For the runtime layer; policy does not read them |

Documented strictness rules:

- **Unknown keys are ignored** → a new config also loads on an old binary.
- **A wrongly typed known key is rejected**, the message names the key
  (`default_policy.size_threshold_bytes: expected a number`).
- **The `backends` section replaces the default table** (does not add to it). The file is the
  single authority for "what exists"; otherwise a file listing only cyclone would silently
  leave fastdds enabled.
- **A rule cannot point at an undeclared backend** (`type_rules[0].backend: 'ciclone' is not
  declared in backends`). A typo never matches at runtime — it looks like "random routing",
  which is why it is a load error.
- **Tables are not silently truncated**: more than 16 rules is rejected.
- If loading fails, `cfg` **reverts to defaults**; there is no half-loaded policy.

## 4. Inspection: `mo_router_probe`

Asks the policy without a live system; produces the same decision record:

```sh
cmake --build build-zmq --target mo_router_probe
./build-zmq/tools/mo_router_probe --size 512                    # small
./build-zmq/tools/mo_router_probe --size 49152                  # large
./build-zmq/tools/mo_router_probe --size 100 --area 1 --service 2 --operation 5
./build-zmq/tools/mo_router_probe --size 256 --qos 3
./build-zmq/tools/mo_router_probe --size 256 --unhealthy cyclone:0.5
./build-zmq/tools/mo_router_probe --backend zmq --size 100
```

Real outputs (2026-11-22):

```
backend=cyclone  decision=size_threshold reason=-                          fell_back=0
backend=fastdds  decision=size_threshold reason=-                          fell_back=0
backend=fastdds  decision=type_rule      reason=pdu-bind-large-blob        fell_back=0
backend=fastdds  decision=qos            reason=-                          fell_back=0
backend=fastdds  decision=fallback       reason=preferred backend unavailable fell_back=1
backend=zmq      decision=override       reason=-                          fell_back=0
backend=-        decision=unavailable    reason=no backend available ...    fell_back=0
```

Exit codes (script-friendly): `0` routed · `2` config/usage error · `3` policy rejected.

As a SIEM record:

```sh
MO_LOG_FORMAT=json ./build-zmq/tools/mo_router_probe --size 49152
{"ts":"...","severity":"INFO","event":"mo.routing.decide","app":"mo_router_probe", ... ,
 "backend":"fastdds","decision":"size_threshold","reason":"-","size_bytes":"49152",
 "area":"any","service":"any","operation":"any","qos":"any","override":"-","fell_back":"0",
 "msg":"policy chose fastdds (size_threshold)"}
```

## 5. Runtime wiring (B-042)

B-041 delivered the pure decision engine; B-042 wires it into the **real send path** of the
demo processes. The vendor tree (`ccsdsmo_malc_plusdds/**`) is not touched — the recording
point is where a message is handed to a backend (or taken from it):

```
demo/src/mo_pubsub_demo.c ─ mo_app_router_start(backend_name, g_backend)   ← before the actors are born
    │                        (config: MO_ROUTER_CONFIG env or the build-time
    │                         default config/mo_dds_router.json)
    ├─ app files (pubsub_app_*.c, invoke_app_*.c)
    │    around every testarea/mal call:
    │    t0 = mo_app_router_now_us()          (CLOCK_MONOTONIC µs)
    │    rc = <real send/receive>
    │    mo_app_router_note_tx(msg, rc, now_us - t0)   /  note_rx()
    │
    └─ shutdown (B-023 single-exit rule):
         mo_app_router_stop()     ← BEFORE mo_app_log_stop: the last partial window
         │                           is flushed, instance detachment
         mo_app_log_stop()         ← sinks are closed
         mo_app_destroy_actor() ×N ← actor threads are joined
         mo_backend_destroy()
         mo_app_router_shutdown()  ← LAST: the router lock is released
```

Design decisions:

- **Two-phase shutdown:** `stop()` prints the last `mo.routing.stats` window to open sinks;
  until the actor threads are joined, the `g_started` flag turns notes into no-ops
  (locking a destroyed mutex would be UB). `shutdown()` releases the lock,
  after everything is done.
- **Single slot:** each demo creates exactly one backend; only that live backend is
  registered with the router (`mo_router_add_backend(name, backend)`), notes go through this
  name. Slots with a NULL backend cannot mirror stats; policy divergence (§6) is already documented.
- **Broker acks/notifies are also send attempts** → they are also wired to `note_tx`
  (`mal_endpoint_return_operation` / `mal_endpoint_init_operation` wrappers). The error
  path (`on_notify_error`) was skipped to keep the diff narrow.

### Evidence: `scripts/check_routing.sh`

A real three-role pubsub scenario (broker + publisher + subscriber, four OS-selected
ports, real response routing with `--map`) runs with `MO_ROUTER_WINDOW_SEC=1` + a JSONL log
file; the file is audited line by line:

1. every `mo.routing.decide` record is **strict** JSON (duplicate-key rejection) and has the full field set:
   `backend, policy_backend, decision, reason, fell_back, size_bytes, interaction,
   msg_id, latency_us, status`;
2. ≥1 `mo.routing.stats` window summary;
3. consistency: `Σ(stats.tx) == number of decides` (every counted send attempt produces exactly one
   decision), `tx > 0`, `rx > 0`.

Sample records (testarea traffic: area=200 → type_rule does not match, the decision comes from
the size threshold; the policy says cyclone, the carrier is zmq — live evidence of the §6 divergence):

```json
{"severity":"INFO","event":"mo.routing.decide","backend":"zmq","policy_backend":"cyclone",
 "decision":"size_threshold","reason":"","fell_back":"0","size_bytes":"16","area":"200",
 "service":"1","operation":"6","qos":"1","interaction":"PUBSUB","msg_id":"0",
 "latency_us":"38","status":"ok","msg":"sent message on zmq (size_threshold)"}
{"severity":"INFO","event":"mo.routing.stats","backend":"zmq","state":"healthy",
 "tx":"1","rx":"2","errors":"0","p50_us":"23","p99_us":"23","fallback_events":"0",
 "window_sec":"1","msg":"backend zmq: window closed"}
```

The same pattern was verified in the invoke demo too (consumer→provider `INVOKE` + ack/response
from the provider; `decide=3, win_tx=3, win_rx=3`).

## 6. Known limits (honestly)

- ~~**Decision ≠ record.**~~ **Delivered in B-042:** the decision record (`mo.routing.decide`)
  and the window summary (`mo.routing.stats`) are produced on the real send path — see §5.
  The `reason` field is not yet filled meaningfully from every branch (empty on the size-threshold branch).
- **Being "enabled" in the config does not mean the backend exists.** Cyclone and Fast DDS
  are not vendored yet (B-020/B-030). The router integration must intersect the decided backend
  with **registered backends**; the probe deliberately does not (it audits the config).
  Because the demo registers only its own live backend, `policy_backend != backend`
  divergence is normal (§5's sample record shows this).
- **Discovery planes are separate:** the policy is in-application routing; the other ends must
  listen on both carriers or a bridge node must be set up (ARCHITECTURE "Policy Engine").
- The threshold (8192 B) was measured by the B-043 benchmark: the p50 crossover where fastdds
  beats cyclone sits at the 256 KB sweep ceiling, so the default is **not calibrated** — see
  [BENCH.md](BENCH.md) for the data and the recommendation (the number is an operator knob via
  `size_threshold_bytes` in the router config).
