#!/bin/bash
# check_logging.sh — verifies the structured-logging path (B-070) end to end.
#
# Unit tests pin the record format; this script proves the runtime wiring:
#   1. JSON   — real multi-process pubsub run, every line parsed and checked
#               for DUPLICATE keys (a record with two "host" keys is rejected by
#               strict collectors, so it must be impossible).
#   2. Syslog — a local UDP collector receives the RFC 5424 records the sink
#               ships, i.e. the SIEM path works without a real SIEM.
#
# Usage: scripts/check_logging.sh [build-dir]     (default: ./build-zmq)
#        MO_CHECK_LOGGING_PORT=5514 scripts/check_logging.sh   # pin the syslog port
# Exit:  0 all good, 1 a check failed.
#
# Ports are picked by the OS unless pinned, so two copies of this script (or a
# real collector on 514/5514) cannot collide. Processes are tracked by PID, not
# by pkill pattern, so a parallel demo run is never touched.
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$ROOT/build-zmq}"
BIN="$BUILD/demo/mo_pubsub_demo"
JSONL="$(mktemp)"
SYSLOG_OUT="$(mktemp)"
SYSLOG_ERR="$(mktemp)"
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
  rm -f "$JSONL" "$SYSLOG_OUT" "$SYSLOG_ERR"
}
trap cleanup EXIT

wait_for_log() { # file pattern timeout_tenths
  local i=0
  while [ "$i" -lt "$3" ]; do
    grep -q "$2" "$1" 2>/dev/null && return 0
    sleep 0.1; i=$((i + 1))
  done
  return 1
}

NET_PORT="${MO_CHECK_LOGGING_ZMQ_PORT:-$(pick_port)}"
SYSLOG_PORT="${MO_CHECK_LOGGING_PORT:-$(pick_port)}"

echo "== 1/2 JSON: three roles, one network (zmq port $NET_PORT) =="
run_role() { # role
  MO_LOG_LEVEL=notice MO_LOG_FORMAT=json MO_LOG_FILE="$JSONL" \
  MO_LOG_APP=mo-check MO_LOG_HOST=check-host \
    "$BIN" --role "$1" --port "$NET_PORT" >/dev/null 2>&1 &
  PIDS+=($!)
}
run_role broker
sleep 2
run_role subscriber
sleep 1
run_role publisher
sleep 6
for p in "${PIDS[@]}"; do kill -INT "$p" 2>/dev/null; done
sleep 2

JSON_RC=0
python3 - "$JSONL" <<'PY' || JSON_RC=1
import json, sys

def no_dupes(pairs):
    seen = set()
    for k, _ in pairs:
        if k in seen:
            raise ValueError("duplicate key: " + k)
        seen.add(k)
    return dict(pairs)

n, want = 0, {"mo.process.start", "mo.transport.backend.start",
              "mo.transport.backend.stop", "mo.process.stop"}
seen_events = set()
for line in open(sys.argv[1]):
    line = line.strip()
    if not line:
        continue
    rec = json.loads(line, object_pairs_hook=no_dupes)
    for req in ("ts", "severity", "event", "app", "host", "pid"):
        assert req in rec, "missing field %s in %r" % (req, line)
    seen_events.add(rec["event"])
    n += 1
assert n >= 8, "expected >=8 records, got %d" % n
missing = want - seen_events
assert not missing, "missing events: %s" % ", ".join(sorted(missing))
print("   %d records, %d distinct events, no duplicate keys" % (n, len(seen_events)))
PY
[ "$JSON_RC" = 0 ] && echo "   JSON OK" || echo "   JSON FAILED"

echo "== 2/2 RFC 5424 over UDP (collector port $SYSLOG_PORT) =="
python3 - >"$SYSLOG_OUT" 2>"$SYSLOG_ERR" <<PY &
import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(('127.0.0.1', $SYSLOG_PORT))
s.settimeout(12)
print('READY', flush=True)
try:
    while True:
        print(s.recvfrom(65535)[0].decode('utf-8', 'replace'), flush=True)
except socket.timeout:
    pass
PY
LISTENER=$!
PIDS+=($LISTENER)
if ! wait_for_log "$SYSLOG_OUT" '^READY$' 50; then
  echo "   syslog FAILED — collector never bound to 127.0.0.1:$SYSLOG_PORT"
  cat "$SYSLOG_ERR"
  exit 1
fi

MO_LOG_LEVEL=notice MO_LOG_FORMAT=rfc5424 MO_LOG_SYSLOG=127.0.0.1:$SYSLOG_PORT \
MO_LOG_APP=mo-check MO_LOG_HOST=check-host \
  timeout 8 "$BIN" --role broker --port "$((NET_PORT + 1))" >/tmp/mo_check_broker.$$.txt 2>&1
kill $LISTENER 2>/dev/null; wait $LISTENER 2>/dev/null

# grep -c prints "0" *and* exits 1 on no match: never append `|| echo 0` here,
# it yields "0\n0" and makes the comparison below fail with a bogus message.
RECV=$(grep -c '^<' "$SYSLOG_OUT" 2>/dev/null || true)
RECV=${RECV:-0}
if [ "$RECV" -ge 2 ] && grep -q 'mo@32473' "$SYSLOG_OUT"; then
  echo "   syslog OK — $RECV records at [mo@32473]"
else
  echo "   syslog FAILED — got $RECV records (want >=2 with mo@32473)"
  echo "   --- collector stderr ---"; cat "$SYSLOG_ERR"
  echo "   --- broker output ---"; cat "/tmp/mo_check_broker.$$" 2>/dev/null
  rm -f "/tmp/mo_check_broker.$$"
  exit 1
fi
rm -f "/tmp/mo_check_broker.$$"

[ "$JSON_RC" = 0 ] || exit 1
echo "all logging checks passed"
