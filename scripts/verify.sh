#!/usr/bin/env bash
# verify.sh — the evidence gate. "Done" is not an opinion here: it is the output
# of this script. Run it before marking a backlog item [x] and before moving the
# next-step pointer (AGENTS.md döngüsü, adım 3).
#
# Usage: verify.sh [--quick]
#   --quick : guards + ctest in EXISTING build trees (~5 sn)
#   default : + clean configure+build of the promised matrix
#             (plain / zmq / cyclone), live SIEM logging check included (~4 dk)
#
# Exit: 0 = every claimed property holds, 1 = at least one red.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
quick=0
[ "${1:-}" = "--quick" ] && quick=1

results=""
fail=0

step() { # step <ad> <komut...>
    local name="$1"; shift
    local log="/tmp/verify_$(printf '%s' "$name" | tr ' /' '__').log"
    if "$@" > "$log" 2>&1; then
        results="$results  OK   $name"$'\n'
    else
        results="$results  KIRMIZI $name  (günlük: $log)"$'\n'
        fail=1
    fi
}

nproc_() { nproc 2>/dev/null || echo 4; }

# --------------------------------------------------------------- guards first
step "kayıt tutarlılığı (check_tracking)"     bash "$ROOT/scripts/check_tracking.sh"
step "vendor bütünlüğü (check_vendor_complete)" bash "$ROOT/scripts/check_vendor_complete.sh"

if [ "$quick" -eq 1 ]; then
    for d in "$ROOT"/build*/; do
        [ -f "$d/CMakeCache.txt" ] || continue
        name=$(basename "$d")
        n=$(cd "$d" && ctest -N 2>/dev/null | grep -c 'Test *#' || true)
        if [ "${n:-0}" -eq 0 ]; then
            # A tree with no test registration is not evidence — saying "OK"
            # here would be a lie of the exact kind this gate exists to prevent.
            results="$results  BAYAT   ctest $name (test kaydı yok; hızlı kapı kanıt saymaz — yeniden configure)"$'\n'
            continue
        fi
        if (cd "$d" && ctest) > "/tmp/verify_ct_$name.log" 2>&1; then
            results="$results  OK     ctest $name ($n test)"$'\n'
        else
            results="$results  KIRMIZI ctest $name (günlük: /tmp/verify_ct_$name.log)"$'\n'; fail=1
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
            && { results="$results  OK   matris: $name (configure+build+ctest)"$'\n'; built[$name]=1; } \
            || { results="$results  KIRMIZI matris: $name (günlük: /tmp/verify_{cfg,bld,ct}_$name.log)"$'\n'; fail=1; }
    done

    # ------------------------------------------- live SIEM evidence (real run)
    if [ -n "${built[zmq]:-}" ]; then
        step "canlı loglama (JSONL + RFC 5424 UDP)" bash "$ROOT/scripts/check_logging.sh" "$ROOT/build-verify-zmq"
    else
        results="$results  ATLANDI canlı loglama (zmq ağacı kurulamadı)"$'\n'
    fi

    # ------------------------------------------------ record cleanup + re-check
    for name in plain zmq cyclone; do rm -rf "$ROOT/build-verify-$name"; done
    step "kayıt tutarlılığı (koşu sonrası)" bash "$ROOT/scripts/check_tracking.sh"
fi

printf '\n=== DOĞRULAMA ÖZET ===\n%s' "$results"
if [ "$fail" -ne 0 ]; then
    echo "VERIFY: KIRMIZI — hiçbir madde DONE işaretlenemez, işaretçi ilerletilemez."
    exit 1
fi
echo "VERIFY: YEŞİL — kanıt kapısı geçti; AGENTS.md adım 4-6 uygulanabilir."
exit 0
