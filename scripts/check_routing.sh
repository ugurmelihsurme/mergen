#!/bin/bash
# check_routing.sh — verifies the mo.routing.* reporting path (B-042 / REQ-REP-01) live.
#
# Unit tests pin the record maths (tests/test_router.cpp); this script proves
# the runtime wiring: the real multi-process pubsub demo (broker + publisher +
# subscriber) runs against one network with a 1 s stats window and a JSONL
# log file, then the file is audited line by line:
#
#   1. every mo.routing.decide record parses STRICTLY (duplicate keys are
#      rejected — strict collectors would drop the whole record) and carries
#      the full field set: backend, policy_backend, decision, reason,
#      fell_back, size_bytes, interaction, msg_id, latency_us, status;
#   2. at least one mo.routing.stats window summary was emitted;
#   3. the windowed counters agree with the traffic: tx is non-zero and the
#      sum of window tx equals the number of decide records (every counted
#      send attempt produced exactly one decision, and vice versa); rx is
#      non-zero (the receive path is wired too).
#
# Usage: scripts/check_routing.sh [build-dir]     (default: ./build-zmq)
# Exit:  0 all good, 1 a check failed.
#
# Same ground rules as check_logging.sh: ports are picked by the OS unless
# pinned, so parallel runs cannot collide; processes are tracked by PID, never
# by pkill pattern, so a parallel demo run is never touched.
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$ROOT/build-zmq}"
BIN="$BUILD/demo/mo_pubsub_demo"
JSONL="$(mktemp)"
PIDS=()

[ -x "$BIN" ] || { echo "not built: $BIN  (cmake --preset ... && cmake --build)"; exit 1; }

pick_port() {
  python3 -c 'import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()'
}

cleanup() {
  for p in "${PIDS[@]:-}"; do kill "$p" 2>/dev/null; done
  rm -f "$JSONL"
}
trap cleanup EXIT

# zmq needs real reply routing for the pubsub flow to complete: every process
# binds a distinct port (MO_ZMQ_BIND_PORT) and learns every peer's port through
# --map (matched on the URI path). Without the map the acks fall back to the
# canonical port — i.e. back into the sender's own ROUTER — and the scenario
# stalls after the first message (docs/MO_LOG.md mo.transport.route.unmapped).
# Four OS-picked ports, no arithmetic neighbours, so parallel runs cannot
# collide. MO_LOG_LEVEL=info (not notice): decide/stats are emitted at INFO.
CANON_PORT="${MO_CHECK_ROUTING_ZMQ_PORT:-$(pick_port)}"
BROKER_PORT="$(pick_port)"
PUBLISHER_PORT="$(pick_port)"
SUBSCRIBER_PORT="$(pick_port)"

# The demo must be able to find the router config; point it at the repo copy
# explicitly so the check does not depend on the working directory.
ROUTER_CONFIG="$ROOT/config/mo_dds_router.json"

echo "== routing: three roles, one network (canonical $CANON_PORT, window 1 s) =="
run_role() { # role bind_port
  env MO_LOG_LEVEL=info MO_LOG_FORMAT=json MO_LOG_FILE="$JSONL" \
      MO_LOG_APP=mo-check MO_LOG_HOST=check-host \
      MO_ROUTER_WINDOW_SEC=1 MO_ROUTER_CONFIG="$ROUTER_CONFIG" \
      MO_ZMQ_BIND_PORT="$2" \
    "$BIN" --role "$1" --port "$CANON_PORT" \
      --map="pubsub_app/myprovider=$PUBLISHER_PORT" \
      --map="pubsub_app/myconsumer=$SUBSCRIBER_PORT" \
      --map="pubsub_app/broker=$BROKER_PORT" >/dev/null 2>&1 &
  PIDS+=($!)
}
run_role broker "$BROKER_PORT"
sleep 2
run_role subscriber "$SUBSCRIBER_PORT"
sleep 1
run_role publisher "$PUBLISHER_PORT"
# The full flow (register→publish_register→publish→notify→deregister×2) needs a
# few seconds: the publisher sleeps 1 s twice around the publish. 8 s covers it.
sleep 8
# Graceful stop: each process flushes its final stats window before the log
# sinks close (the audit below relies on the flushed records being present).
for p in "${PIDS[@]}"; do kill -INT "$p" 2>/dev/null; done
sleep 2

AUDIT_RC=0
python3 - "$JSONL" <<'PY' || AUDIT_RC=1
import json, sys

def no_dupes(pairs):
    seen = set()
    for k, _ in pairs:
        if k in seen:
            raise ValueError("duplicate key: " + k)
        seen.add(k)
    return dict(pairs)

DECIDE_WANT = ("backend", "policy_backend", "decision", "reason", "fell_back",
               "size_bytes", "interaction", "msg_id", "latency_us", "status")
STATS_WANT = ("backend", "state", "tx", "rx", "errors", "p50_us", "p99_us",
              "fallback_events", "window_sec")

n_decide = n_stats = 0
win_tx = win_rx = 0
for line in open(sys.argv[1]):
    line = line.strip()
    if not line:
        continue
    rec = json.loads(line, object_pairs_hook=no_dupes)
    ev = rec.get("event")
    if ev == "mo.routing.decide":
        n_decide += 1
        for f in DECIDE_WANT:
            assert f in rec, "decide record missing field %s: %s" % (f, line)
        assert rec["status"] in ("ok", "failed"), "bad status: %s" % line
        assert rec["interaction"], "empty interaction: %s" % line
        assert rec["backend"], "empty backend: %s" % line
    elif ev == "mo.routing.stats":
        n_stats += 1
        for f in STATS_WANT:
            assert f in rec, "stats record missing field %s: %s" % (f, line)
        win_tx += int(rec["tx"])
        win_rx += int(rec["rx"])

assert n_decide >= 1, "no mo.routing.decide records — send path not wired"
assert n_stats >= 1, "no mo.routing.stats records — window never closed/flushed"
assert win_tx > 0, "stats tx counters are zero — no traffic counted"
assert win_rx > 0, "stats rx counters are zero — receive path not wired"
assert win_tx == n_decide, (
    "windowed tx sum (%d) != decide records (%d): every counted send attempt "
    "must produce exactly one decision" % (win_tx, n_decide))

print("   %d decide + %d stats records, no duplicate keys; "
      "windowed tx=%d rx=%d" % (n_decide, n_stats, win_tx, win_rx))
PY
[ "$AUDIT_RC" = 0 ] && echo "   routing JSONL OK" || echo "   routing JSONL FAILED"

[ "$AUDIT_RC" = 0 ] || exit 1
echo "all routing checks passed"