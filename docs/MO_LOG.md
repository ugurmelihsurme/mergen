# MO_LOG — structured logging and SIEM hand-off (B-070)

> Parent doc: [PLAN.md](../PLAN.md) · API: [`include/momaldds/mo_log.h`](../include/momaldds/mo_log.h) · Tests: `tests/test_log_fields.cpp`, `tests/test_log_syslog.cpp`

## 1. Why three layers

| Layer | File | Responsibility |
|---|---|---|
| Interface | `include/momaldds/mo_log.h` | Pure C API. The caller (core, backend, Phase-3 REST server) does not know which library writes. |
| Schema | `maldds/mo_log_fields.{h,c}` | **Wire format**: timestamp, level name, JSON escaping, RFC 5424 header. Pure functions, dependency-free, locked by unit tests. |
| Adapter | `maldds/mo_log_spdlog.cpp` | Level filtering, sinks (stdout / rotating file / UDP / TCP), flush. Vendored **spdlog 1.14.1** (header-only). |

This split has exactly one reason: **if the adapter changes, the SIEM query must not break.** Because the code producing JSON/RFC5424 output does not depend on spdlog, if something else replaces spdlog tomorrow the Splunk/QRadar dashboards still see the same fields — and this claim is tested with `ctest`.

## 2. Startup: logging is OFF by default

No record is produced unless `mo_log_init*()` is called (`mo_log_enabled()` → 0). Demo/daemon processes call `mo_app_log_start()` at start; if the operator provides no environment variables, only the defaults (stdout, `text`, `INFO`) apply.

### Environment variables

| Variable | Accepted values | Default | Note |
|---|---|---|---|
| `MO_LOG_LEVEL` | `emerg alert crit err warning info debug` (+ `error/critical/notice/informational/trace` aliases) | `info` | Records at this level **and more critical** are written (syslog numbering: smaller = more critical). |
| `MO_LOG_FORMAT` | `text` \| `json` \| `rfc5424` | `text` | Unknown value → `text` (the log never goes silent). |
| `MO_LOG_FILE` | path | — (off) | If set, a rotating file sink is added. |
| `MO_LOG_MAX_BYTES` | number | `10485760` (10 MiB) | Rotation threshold. |
| `MO_LOG_MAX_FILES` | number | `5` | Keeps `app.log.1 … .5` → the disk does not fill up on a closed network. |
| `MO_LOG_SYSLOG` | `host` or `host:port` | — (off) | Collector address. |
| `MO_LOG_SYSLOG_PROTO` | `udp` \| `tcp` | `udp` | `tcp` = RFC 6587 octet-counted. |
| `MO_LOG_APP` | name | program name | JSON `app` / syslog APP-NAME. |
| `MO_LOG_HOST` | name | `gethostname()` | JSON `host` / syslog HOSTNAME. |
| `MO_LOG_FACILITY` | `0`–`23` | `16` (`local0`) | Only affects the `rfc5424` PRI value. |

Unknown values are **ignored** — a broken deploy configuration must not silence the log or bring the process down.

## 3. Record schema

Every record has these fields (same meanings in all three formats):

| Field | JSON | RFC 5424 | Meaning |
|---|---|---|---|
| `ts` | `"ts"` | TIMESTAMP | ISO8601 UTC, ms: `2026-11-21T18:48:26.333Z` |
| `severity` | `"severity":"INFO"` | PRI + SD `severity=` | Syslog level name (0–7) |
| `event` | `"event"` | MSGID + SD `event=` | **The key of the query** — immutable dotted identity |
| `app` | `"app"` | APP-NAME | Process identity |
| `host` | `"host"` | HOSTNAME | Machine |
| `pid` | `"pid"` | PROCID | Process id |
| `msg` | `"msg"` (last) | MSG | Human-readable text |
| extra fields | `"backend":"zmq"` | SD `param=` | Key/value provided by the caller |

**Reserved keys:** `ts, severity, event, app, host, pid, msg, facility`. If a caller passes fields with these names, the field is dropped (`mo_log_key_is_reserved()`) so the record does not produce **duplicate keys**. Example: the transport tried to log its bind address as `host` — it now uses `bind_host`, and the formatter blocks this class of error in general.

### Sample records (without a live run)

```json
{"ts":"2026-11-22T07:41:01.430Z","severity":"NOTICE","event":"mo.process.start","app":"mo-demo","host":"fedora","pid":49864,"role":"broker","log_targets":"file:/tmp/mo_siem.jsonl stdout","log_format":"json","msg":"mo_pubsub_demo starting as broker"}
{"ts":"2026-11-22T07:41:01.431Z","severity":"NOTICE","event":"mo.transport.backend.start","app":"mo-demo","host":"fedora","pid":49864,"backend":"zmq","bind_host":"localhost","bind_port":"6700","uri_port":"6666","service_map":"custom","msg":"starting malzmq transport on localhost:6700"}
```

```
<133>1 2026-11-22T07:41:06.537Z fedora mo-demo 49931 mo.transport.backend.start [mo@32473 severity="NOTICE" event="mo.transport.backend.start" backend="zmq" bind_host="localhost" bind_port="6700" uri_port="6666" service_map="custom"] starting malzmq transport on localhost:6700
```

## 4. Event catalog (`event`)

The `event` field is the key of SIEM saved searches; **the text (`msg`) changes, the event does not.** When adding a new event, also update this table.

| `event` | Level | Where | Fields |
|---|---|---|---|
| `mo.process.start` | NOTICE | `demo/src/app_log.c` | `role`, `log_targets`, `log_format` |
| `mo.process.stop` | NOTICE | `demo/src/app_log.c` | `role`, `stats` (`tx=.. rx=.. errors=..`), `fallback_events` |
| `mo.transport.backend.start` | NOTICE | `maldds/backend_zmq.c` | `backend`, `bind_host`, **`bind_port` = the port the socket actually bound**, `uri_port` = URI base port, `service_map` |
| `mo.transport.backend.start_failed` | ERR | `maldds/backend_zmq.c` | `backend`, `rc` |
| `mo.transport.backend.stop` | NOTICE | `maldds/backend_zmq.c` | `backend` |
| `mo.transport.route.unmapped` | WARNING | `maldds/backend_zmq.c` | `uri`, `port`, `reason` — **in multi-process runs the only sign that traffic is silently returning to its own port because `--map` is missing** |
| `mo.routing.decide` | INFO (rejection: WARNING) | `maldds/mo_router_emit.c` (B-042; the demo send path feeds it via `demo/src/app_router.c`) | `backend` (real carrier), `policy_backend` (engine preference), `decision` (`override/type_rule/size_threshold/qos/fallback/unavailable`), `reason`, `size_bytes`, `area`, `service`, `operation`, `qos`, `interaction`, `msg_id`, `latency_us`, `status`, `fell_back` — **queryable trail of routing decisions** |
| `mo.routing.stats` | INFO | `maldds/mo_router_emit.c` (B-042; window close + end-of-process flush) | `backend`, `state`, `tx`, `rx`, `errors`, `p50_us`, `p99_us`, `fallback_events`, `window_sec` — **window-based health summary** |
| `mo.routing.probe` | DEBUG | `tools/mo_router_probe.c` | config summary (backend/rule/threshold counts) |
| `mo.log.unnamed` | — | formatter | placeholder when `event` was not provided |

This table grows when the Phase 2c policy/router (`mo.routing.*`) and Phase 3 REST (`mo.api.*`) events are added.

## 5. SIEM integration

### A) JSON + file (recommended; best fit for a closed network)

```bash
MO_LOG_FORMAT=json MO_LOG_FILE=/var/log/mo/mo.jsonl ./mo_pubsub_demo --role broker
```

- **Filebeat / Fluent Bit / Vector / Loki**: `json` parser + map the `ts` field to `@timestamp`. Records are one line; no multiline merging needed.
- Every record is flushed immediately; a tailing shipper never sees a pending line. The disk-sync cost is a deliberate choice and does not affect the transport.
- Suggested Elastic mapping: `event.action = event`, `process.pid = pid`, `host.name = host`.

### B) Syslog (Splunk / QRadar / ArcSight)

```bash
MO_LOG_FORMAT=rfc5424 MO_LOG_SYSLOG=siem.internal:514 ./mo_pubsub_demo --role subscriber
```

- UDP 514 by default; for a TCP collector use `MO_LOG_SYSLOG_PROTO=tcp` (RFC 6587 octet-counted).
- SD-ID **`mo@32473`** (32473 = IANA "documentation" PEN; the traditional choice for a private SD-ID). QRadar/ARCSIGHT parsers are set up on this SD element.
- Facility `local0` (16) → routed to the collector with a `local0.*` rule.
- On Windows the UDP/TCP sink requires `ws2_32`; the `mo_dds` target links it automatically.

### C) Human eye

`MO_LOG_FORMAT=text` (default) + stdout: `ts SEVERITY [app:pid] event k=v | msg`.

### Saved search examples

```
# If the transport never started again:
event="mo.transport.backend.start_failed"

# Missing --map (wrong port map) — precursor of silent data loss:
event="mo.transport.route.unmapped"

# How many messages a process saw (alert threshold is set on this):
event="mo.process.stop" | table host, role, stats, fallback_events
```

## 6. Programmatic usage (C)

```c
#include "momaldds/mo_log.h"

mo_log_init_env("mo_api_server");                    /* reads from env */

mo_log_write(MO_LOG_INFO, "mo.api.request", "handled %s in %u us", path, us);

mo_log_field_t f[2];
f[0].key = "backend";   f[0].value = "fastdds";
f[1].key = "area";      f[1].value = "1";
mo_log_write_fields(MO_LOG_WARNING, "mo.routing.fallback", f, 2,
                    "moved %s traffic to %s", svc, "cyclone");

mo_log_shutdown();                                    /* flush + close sinks */
```

Rules:
- Do not produce expensive text: guard with `if (mo_log_enabled(MO_LOG_DEBUG)) { ... }`.
- Strings inside `fields` must stay valid for the duration of the call (they are not copied).
- Logging **never brings the process down**: if a sink cannot be opened, a warning is written to stderr and the transport keeps running.
- `mo_log_init` may be called again (for the REST server that re-reads config the sinks change).

## 7. Tests and known limits

- `tests/test_log_fields.cpp` — JSON schema, escaping, **reserved-key regression**, measure/truncate contract.
- `tests/test_log_syslog.cpp` — RFC 5424 PRI + HEADR + SD escaping, NIL (`-`) placeholders, text format.
- `tests/test_service_map.cpp`, `tests/test_map_args.cpp` — routing/CLI pure logic.
- Run: `ctest` (or `./build-zmq/tests/mo_unit_tests`). These tests **need no network/disk**; the format contract is locked here.
- **Live connection check:** `scripts/check_logging.sh [build-dir]` — actually runs the three roles, parses the written JSON line by line and hunts for **duplicate keys**, then opens a UDP collector and verifies RFC 5424 records are actually delivered (SIEM test without a SIEM). Ports are taken from the OS, allowing parallel runs; can also be run as a post-deploy smoke test.

Known limits (deliberate):
- **`stats` (`tx/rx/errors`) comes from two sources.** In the ZMQ backend messages flow directly through `mal_ctx`, so the vtable wrapper's own view still returns `0`; the real counters are fed in B-042 from application-level send-path notes (`mo_app_router_note_tx/rx` → `mo_backend_t.stats`) — the `mo.process.stop` record now shows real tx/rx. This covers only the paths the demo processes note: if another send path inside the vendor is not noted, the counters will not see it (silent-loss detection can still be done via an ingest gap on the collector side).
- **Per-record flush** → at high message rates the disk I/O measurement should be tied to the Phase 2c benchmark (batch/async sink if needed).
- The syslog sink is **best-effort** (UDP can lose; on TCP, records drop if the collector goes down). Reliable delivery (persistent queue / RELP) is out of scope — the SIEM side's collector must be chosen accordingly.
- TLS (RFC 5425 / 6514) is **not implemented**; on a closed network it is usually tunneled on the syslog-ng/collector side.
- Per-record line limit is 4 KiB; overflowing `msg`/fields are truncated (the truncate snprintf contract is measurable: if the formatter's return value is greater than the written length, it was truncated).
- The clock assumes system UTC; no clock-skew correction is done in `ts` production (on the SIEM side trust `ts`, not ingest time).
