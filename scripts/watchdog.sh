#!/usr/bin/env bash
# watchdog.sh — runs the hourly stall check for real, even while nobody is
# looking at the terminal.
#
# stall_check.sh answers "are we stuck?" when asked. This asks on a timer, so
# the one-hour rule is enforced by the clock instead of by whoever remembers.
# It never edits the backlog or re-plans by itself: re-planning is a judgement
# call, and a script that rewrites the plan unattended is how plans rot.
#
# Usage:
#   scripts/watchdog.sh [--every SECONDS] [--limit SECONDS] [--once]
#     --every N  poll interval, default 900 (15 dk; detection granularity for
#                a 3600 s threshold)
#     --limit N  passed through to stall_check.sh, default 3600
#     --once     run a single poll and exit (for cron/systemd timers)
#
# Exit: 0 = one poll, fresh. 2 = one poll, stale (only meaningful with --once).
# While looping it keeps running; Ctrl-C stops it. Alerts are appended to
# .mo/stall_alerts.log so a stale hour leaves a trace even if the terminal is gone.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
every=900
limit=3600
once=0

while [ $# -gt 0 ]; do
    case "$1" in
        --every) every="${2:?--every needs seconds}"; shift 2 ;;
        --limit) limit="${2:?--limit needs seconds}"; shift 2 ;;
        --once)  once=1; shift ;;
        -h|--help) sed -n '2,20p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "bilinmeyen argüman: $1" >&2; exit 1 ;;
    esac
done

alert() {
    mkdir -p "$ROOT/.mo"
    printf '%s\tSTALE\tyeniden planlama gerekli\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)" \
        >> "$ROOT/.mo/stall_alerts.log"
    printf '\a' 2>/dev/null || true
    cat <<EOF

########################################################################
#  TIKANMA: son tamamlamadan bu yana eşik aşıldı. Kod yazmayı bırak.
#  Yapılacak (AGENTS.md §Yeniden planlama):
#    1) bash scripts/stall_check.sh          → engelleri oku
#    2) PLAN.md "Engeller" bölümünü güncelle (engel + karar)
#    3) engeli kaldıran maddeyi BACKLOG'a ekle/böl, gerekirse
#       bash scripts/advance_next.sh <B-XXX> "yeniden plan: <gerekçe>"
#    4) bash scripts/verify.sh --quick       → yeşilse devam
#  Kayıt: .mo/stall_alerts.log
########################################################################

EOF
}

poll() {
    local out rc
    out=$(bash "$ROOT/scripts/stall_check.sh" --limit "$limit" 2>&1); rc=$?
    printf '%s\n' "$out"
    [ "$rc" -eq 2 ] && alert
    return "$rc"
}

if [ "$once" -eq 1 ]; then
    poll; exit $?
fi

echo "watchdog: her ${every}s yoklama, eşik ${limit}s · çıkış: Ctrl-C"
trap 'echo "watchdog: durdu"; exit 0' INT TERM
while :; do
    poll || true
    sleep "$every"
done
