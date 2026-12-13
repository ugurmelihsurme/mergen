#!/bin/bash
# check_rest.sh — verifies the REST server wire contract (B-052 / REQ-API-02) live.
#
# The unit tests pin the core logic (tests/test_rest_core.cpp: channel queues,
# long-poll drain, windowed stats); this script proves the HTTP wiring: the
# real mo_rest_server runs on an OS-picked port and every endpoint is
# exercised over the wire:
#
#   1. POST /v1/messages: 200 + JSON ok; malformed body -> 400; empty
#      channel -> 400 (validation; counted in the stats errors);
#   2. GET /v1/streams/{topic}/poll: messages in publish order; unknown
#      topic -> count 0; the long poll actually WAITS (idle topic,
#      timeout_ms=400 -> elapsed >= 300 ms, count 0);
#   3. GET /v1/stats: window_sec/tx/rx/errors + per-channel (tx, rx) pairs
#      exactly matching the traffic this script pushed through;
#   4. GET /v1/policy: the routing policy serialized from the config file
#      (backends, type rules, threshold, fallback);
#   5. NiFi flow simulation — the wire contract InvokeHTTP/GetHTTP speak:
#      an upstream POSTs to ingest, a GetHTTP-style poll reads it, an
#      InvokeHTTP-style relay POSTs to egress, the egress poll sees it;
#   6. unknown route -> 404; SIGINT stops the server gracefully.
#
# Usage: scripts/check_rest.sh [build-dir]     (default: ./build)
# Exit:  0 all good, 1 a check failed.
#
# Same ground rules as check_routing.sh: the port is picked by the OS, the
# process is tracked by PID (never a pkill pattern). MO_ROUTER_WINDOW_SEC
# overrides the config's 5 s stats window so the counter assertions cannot
# race a window expiry (mo_router_load_config contract).
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$ROOT/build}"
BIN="$BUILD/rest/mo_rest_server"

[ -x "$BIN" ] || { echo "not built: $BIN  (cmake --build $BUILD)"; exit 1; }

pick_port() {
  python3 -c 'import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()'
}

PORT="$(pick_port)"
TSV="$(mktemp)"
HDRS="$(mktemp)"
BODY="$(mktemp)"
LOG="$(mktemp)"
PIDS=()

cleanup() {
  for p in "${PIDS[@]:-}"; do kill "$p" 2>/dev/null; done
  rm -f "$TSV" "$HDRS" "$BODY" "$LOG"
}
trap cleanup EXIT

note() { printf '%s\t%s\n' "$1" "$2" >>"$TSV"; }

# One request: sets REQ_CODE / REQ_BODY; response headers land in $HDRS.
req() { # method url [json-body]
  local m="$1" u="$2" d="${3:-}"
  if [ -n "$d" ]; then
    REQ_CODE="$(curl -s -o "$BODY" -D "$HDRS" -w '%{http_code}' \
      -X "$m" -H 'Content-Type: application/json' -d "$d" \
      "http://127.0.0.1:$PORT$u")"
  else
    REQ_CODE="$(curl -s -o "$BODY" -D "$HDRS" -w '%{http_code}' \
      -X "$m" "http://127.0.0.1:$PORT$u")"
  fi
  REQ_BODY="$(cat "$BODY")"
}

save() { # name — record the last req() as three audit lines
  note "$1.code" "$REQ_CODE"
  note "$1.body" "$REQ_BODY"
  note "$1.ctype" "$(grep -i '^content-type:' "$HDRS" | tr -d '\r' | cut -d' ' -f2-)"
}

echo "== rest: wire contract on 127.0.0.1:$PORT =="
MO_ROUTER_WINDOW_SEC=300 "$BIN" --port "$PORT" --bind 127.0.0.1 \
  --policy "$ROOT/config/mo_dds_router.json" >"$LOG" 2>&1 &
PIDS+=($!)

ready=0
for _ in $(seq 1 50); do
  curl -sf -o /dev/null "http://127.0.0.1:$PORT/v1/stats" && { ready=1; break; }
  sleep 0.1
done
if [ "$ready" -ne 1 ]; then
  echo "server did not come up on port $PORT; log tail:"
  tail -20 "$LOG"
  exit 1
fi

# 1. POST /v1/messages — happy path + the two validation failures
req POST /v1/messages '{"channel":"telemetry","payload":"alpha"}'; save post_alpha
req POST /v1/messages '{"channel":"telemetry","payload":"beta"}';  save post_beta
req POST /v1/messages 'not-json';                                  save post_malformed
req POST /v1/messages '{"channel":"","payload":"x"}';              save post_empty_channel

# 2. GET /v1/streams/{topic}/poll — drain order, unknown topic, real wait
req GET '/v1/streams/telemetry/poll?timeout_ms=0';   save poll_telemetry
req GET '/v1/streams/never-seen/poll?timeout_ms=0';  save poll_unknown
t0="$(date +%s%N)"
req GET '/v1/streams/idle/poll?timeout_ms=400';      save poll_idle
t1="$(date +%s%N)"
note poll_idle.elapsed_ms "$(( (t1 - t0) / 1000000 ))"

# 3. NiFi flow simulation: ingest -> GetHTTP-style poll -> InvokeHTTP relay
req POST /v1/messages '{"channel":"ingest","payload":"hello"}";        save flow_post_ingest
req GET  '/v1/streams/ingest/poll?timeout_ms=1000';                    save flow_get_ingest
req POST /v1/messages '{"channel":"egress","payload":"hello-relayed"}"; save flow_post_egress
req GET  '/v1/streams/egress/poll?timeout_ms=0';                       save flow_get_egress

# 4. stats / policy / 404
req GET /v1/stats;  save stats
req GET /v1/policy; save policy
req GET /v1/nope;   save notfound

# Graceful stop: SIGINT must end the server within ~3 s (httplib stop()).
kill -INT "${PIDS[0]}" 2>/dev/null
stopped=0
for _ in $(seq 1 30); do
  kill -0 "${PIDS[0]}" 2>/dev/null || { stopped=1; break; }
  sleep 0.1
done
[ "$stopped" -eq 1 ] || kill -9 "${PIDS[0]}" 2>/dev/null
note shutdown.graceful "$stopped"

python3 - "$TSV" <<'PY'
import json, sys

a = {}
for line in open(sys.argv[1]):
    line = line.rstrip("\n")
    if not line:
        continue
    k, _, v = line.partition("\t")
    a[k] = v

fails = []

def check(name, cond, detail=""):
    if cond:
        print("  ok   " + name)
    else:
        fails.append(name)
        print("  FAIL " + name + (("  | " + detail) if detail else ""))

def body(name):
    return json.loads(a[name + ".body"])

# 1. POST /v1/messages
check("post accepted: 200 + status ok",
      a["post_alpha.code"] == "200" and body("post_alpha").get("status") == "ok",
      a["post_alpha.body"])
check("post echoes the channel", body("post_alpha").get("channel") == "telemetry")
check("second post accepted", a["post_beta.code"] == "200")
check("malformed body -> 400", a["post_malformed.code"] == "400",
      a["post_malformed.body"])
check("empty channel -> 400", a["post_empty_channel.code"] == "400",
      a["post_empty_channel.body"])
check("json content type", "json" in a.get("post_alpha.ctype", ""),
      a.get("post_alpha.ctype", ""))

# 2. poll semantics
p = body("poll_telemetry")
check("poll drains in publish order",
      p.get("count") == 2 and p.get("messages") == ["alpha", "beta"],
      a["poll_telemetry.body"])
check("poll unknown topic: count 0", body("poll_unknown").get("count") == 0)
check("long poll really waits (>=300 ms of 400 ms)",
      body("poll_idle").get("count") == 0 and int(a["poll_idle.elapsed_ms"]) >= 300,
      a["poll_idle.elapsed_ms"] + " ms")

# 3. NiFi flow simulation (InvokeHTTP/GetHTTP wire contract)
check("flow: upstream post ok", body("flow_post_ingest").get("status") == "ok")
check("flow: GetHTTP-style poll sees it",
      body("flow_get_ingest").get("messages") == ["hello"],
      a["flow_get_ingest.body"])
check("flow: InvokeHTTP-style relay ok",
      body("flow_post_egress").get("status") == "ok")
check("flow: egress poll sees the relay",
      body("flow_get_egress").get("messages") == ["hello-relayed"],
      a["flow_get_egress.body"])

# 4. stats — exact counters for the traffic above (tx: alpha beta ingest
#    egress; rx: 2+1+1; errors: the empty-channel post; the malformed body
#    never reached the core)
s = body("stats")
check("stats window_sec >= 1", s.get("window_sec", 0) >= 1, str(s.get("window_sec")))
check("stats tx == 4", s.get("tx") == 4, str(s))
check("stats rx == 4", s.get("rx") == 4, str(s))
check("stats errors == 1", s.get("errors") == 1, str(s))
chans = {c["channel"]: (c["tx"], c["rx"]) for c in s.get("channels", [])}
check("stats per-channel pairs exact",
      chans == {"telemetry": (2, 2), "ingest": (1, 1), "egress": (1, 1)},
      str(chans))

# 5. policy — serialized from config/mo_dds_router.json
pol = body("policy")
names = {b["name"] for b in pol.get("backends", [])}
check("policy backends from config", {"zmq", "cyclone", "fastdds"} <= names,
      str(names))
check("policy type rule serialized",
      any(r.get("backend") == "fastdds" and r.get("reason") == "pdu-bind-large-blob"
          for r in pol.get("rules", [])),
      a["policy.body"])
check("policy size threshold", pol.get("size_threshold_bytes") == 8192)
check("policy fallback on", pol.get("fallback_enabled") is True)

# 6. routing + lifecycle
check("unknown route -> 404", a["notfound.code"] == "404")
check("SIGINT stops gracefully", a["shutdown.graceful"] == "1")

if fails:
    print("check_rest: %d FAILED (%s)" % (len(fails), ", ".join(fails)))
    sys.exit(1)
print("check_rest: ALL OK")
sys.exit(0)
PY
RC=$?

if [ "$RC" -ne 0 ]; then
  echo "--- server log tail ---"
  tail -20 "$LOG"
fi
exit "$RC"