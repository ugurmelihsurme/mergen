#!/usr/bin/env bash
# verify.sh — the evidence gate. "Done" is not an opinion here: it is the output
# of this script. Run it before marking a backlog item [x] and before moving the
# next-step pointer (AGENTS.md loop, step 3).
#
# Usage: verify.sh [--quick]
#   --quick : guards + ctest in EXISTING build trees (~5 s)
#   default : + clean configure+build of the promised matrix
#             (plain / zmq / cyclone), live SIEM logging check included (~4 min)
#
# Exit: 0 = every claimed property holds, 1 = at least one red.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
quick=0
[ "${1:-}" = "--quick" ] && quick=1

results=""
fail=0

step() { # step <name> <command...>
    local name="$1"; shift
    local log="/tmp/verify_$(printf '%s' "$name" | tr ' /' '__').log"
    if "$@" > "$log" 2>&1; then
        results="$results  OK   $name"$'\n'
    else
        results="$results  RED $name  (log: $log)"$'\n'
        fail=1
    fi
}

nproc_() { nproc 2>/dev/null || echo 4; }

# --------------------------------------------------------------- guards first
step "record consistency (check_tracking)"     bash "$ROOT/scripts/check_tracking.sh"
step "vendor integrity (check_vendor_complete)" bash "$ROOT/scripts/check_vendor_complete.sh"

if [ "$quick" -eq 1 ]; then
    for d in "$ROOT"/build*/; do
        [ -f "$d/CMakeCache.txt" ] || continue
        name=$(basename "$d")
        n=$(cd "$d" && ctest -N 2>/dev/null | grep -c 'Test *#' || true)
        if [ "${n:-0}" -eq 0 ]; then
            # A tree with no test registration is not evidence — saying "OK"
            # here would be a lie of the exact kind this gate exists to prevent.
            results="$results  STALE ctest $name (no test registration; the quick gate does not count it as evidence — reconfigure)"$'\n'
            continue
        fi
        if (cd "$d" && ctest) > "/tmp/verify_ct_$name.log" 2>&1; then
            results="$results  OK     ctest $name ($n tests)"$'\n'
        else
            results="$results  RED ctest $name (log: /tmp/verify_ct_$name.log)"$'\n'; fail=1
        fi
    done
else
    # ------------------------------------------------- build matrix, from clean
    matrix=(
        "plain|"
        "zmq|-DMO_TRANSPORT_ZMQ=ON"
        "cyclone|-DMO_TRANSPORT_DDS_CYCLONE=ON"
    )
    declare -A built=()
    for entry in "${matrix[@]}"; do
        name="${entry%%|*}"; extra="${entry#*|}"
        dir="$ROOT/build-verify-$name"
        rm -rf "$dir"
        # shellcheck disable=SC2086
        ( cmake -S "$ROOT" -B "$dir" -DCMAKE_BUILD_TYPE=Release $extra -Wno-dev > /tmp/verify_cfg_$name.log 2>&1 \
          && cmake --build "$dir" -j"$(nproc_)" > /tmp/verify_bld_$name.log 2>&1 \
          && ( cd "$dir" && ctest ) > /tmp/verify_ct_$name.log 2>&1 ) \
            && { results="$results  OK   matrix: $name (configure+build+ctest)"$'\n'; built[$name]=1; } \
            || { results="$results  RED matrix: $name (logs: /tmp/verify_{cfg,bld,ct}_$name.log)"$'\n'; fail=1; }
    done

    # ------------------------------------------- live SIEM evidence (real run)
    if [ -n "${built[zmq]:-}" ]; then
        step "live logging (JSONL + RFC 5424 UDP)" bash "$ROOT/scripts/check_logging.sh" "$ROOT/build-verify-zmq"
    else
        results="$results  SKIPPED live logging (zmq tree not built)"$'\n'
    fi

    # ------------------------------------------- live REST evidence (real run)
    # The server is transport-independent (frozen facade + policy only), so
    # the plain tree is its proof ground.
    if [ -n "${built[plain]:-}" ]; then
        step "live REST (NiFi-compatible JSON)" bash "$ROOT/scripts/check_rest.sh" "$ROOT/build-verify-plain"
    else
        results="$results  SKIPPED live REST (plain tree not built)"$'\n'
    fi

    # ------------------------------------------------ record cleanup + re-check
    for name in plain zmq cyclone; do rm -rf "$ROOT/build-verify-$name"; done
    step "record consistency (after the run)" bash "$ROOT/scripts/check_tracking.sh"
fi

printf '\n=== VERIFICATION SUMMARY ===\n%s' "$results"
if [ "$fail" -ne 0 ]; then
    echo "VERIFY: RED — no item may be marked DONE, the pointer may not advance."
    exit 1
fi
echo "VERIFY: GREEN — the evidence gate passed; AGENTS.md steps 4-6 apply."
exit 0