#!/usr/bin/env bash
# resume.sh — start here. Prints where we are and what to do next, so a fresh
# session (or a CI job) can pick up work without re-reading the chat history or
# asking the user. Single source of truth: BACKLOG.md "SIRADAKİ İŞ".
#
# Usage: resume.sh [--porcelain]   (--porcelain = KEY=VALUE lines for tooling)
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BL="$ROOT/BACKLOG.md"
porcelain=0
[ "${1:-}" = "--porcelain" ] && porcelain=1

[ -f "$BL" ] || { echo "resume: no BACKLOG.md in $ROOT" >&2; exit 1; }

next_line=$(grep -m1 'SIRADAKİ İŞ' "$BL" || true)
next_id=$(printf '%s' "$next_line" | grep -oE 'B-[0-9]+' | head -1)
progress=$(grep -m1 -E '^## İlerleme: [0-9]+/[0-9]+' "$BL" | sed -E 's/^## İlerleme: //')
item=$(grep -m1 -E '\[[ x]\] \*\*'"$next_id"'\*\*' "$BL" || true)

# ------------------------------------------------------------- build trees
# A tree configured before a test was registered still builds and passes, but it
# silently tests less than the current tree — mark it instead of printing "0".
tree_report=""
declare -a tree_lines=()
for d in "$ROOT"/build*/; do
    [ -f "$d/CMakeCache.txt" ] || continue
    name=$(basename "$d")
    feats=""
    grep -q 'MO_TRANSPORT_ZMQ:BOOL=ON' "$d/CMakeCache.txt" 2>/dev/null && feats="$feats zmq"
    grep -q 'MO_TRANSPORT_DDS_CYCLONE:BOOL=ON' "$d/CMakeCache.txt" 2>/dev/null && feats="$feats cyclone"
    grep -q 'BUILD_SHARED_LIBS:BOOL=ON' "$d/CMakeCache.txt" 2>/dev/null && feats="$feats shared"
    ntests=$(cd "$d" && ctest -N 2>/dev/null | grep -c 'Test *#' || true)
    tree_lines+=("$name|${feats:-plain}|${ntests:-0}|$d")
done

if [ "${#tree_lines[@]}" -eq 0 ]; then
    tree_report="    (yok) — ilk yapılandırma: cmake --preset linux-x64"$'\n'
else
    max=0
    for line in "${tree_lines[@]}"; do
        n=$(printf '%s' "$line" | cut -d'|' -f3)
        [ "$n" -gt "$max" ] && max=$n
    done
    for line in "${tree_lines[@]}"; do
        name=$(printf '%s' "$line" | cut -d'|' -f1)
        feats=$(printf '%s' "$line" | cut -d'|' -f2)
        n=$(printf '%s' "$line" | cut -d'|' -f3)
        dir=$(printf '%s' "$line" | cut -d'|' -f4)
        stale=""
        [ "$n" -lt "$max" ] && stale="  ← BAYAT (yeniden configure: cmake -S . -B $name <aynı bayraklar>)"
        tree_report="$tree_report    $name [$feats] testler=$n$stale"$'\n'
    done
fi

dirty=$(git -C "$ROOT" status --porcelain 2>/dev/null | wc -l)
head_commit=$(git -C "$ROOT" log --oneline -1 2>/dev/null || echo '(git yok)')

# ------------------------------------------------------------- stall clock
# The one-hour rule (AGENTS.md) must be visible where the work starts, not in a
# wiki nobody opens. Derived from git by stall_check.sh --porcelain; never a
# second hand-maintained counter.
stall_line="    (ölçülemedi — git geçmişi okunamadı)"
stall_stale=0
if [ -x "$ROOT/scripts/stall_check.sh" ]; then
    pout=$(bash "$ROOT/scripts/stall_check.sh" --porcelain 2>/dev/null)
    prc=$?
    age=$(printf '%s\n' "$pout" | sed -n 's/^AGE_S=//p')
    last=$(printf '%s\n' "$pout" | sed -n 's/^LAST_DONE=//p')
    blk=$(printf '%s\n' "$pout" | sed -n 's/^BLOCKERS=//p')
    [ "${prc:-0}" -eq 2 ] && stall_stale=1
    if [ -n "${age:-}" ]; then
        stall_line="    son tamamlama: ${last:-?} · ${age}s önce · engel: ${blk:-0}"
        if [ "$stall_stale" -eq 1 ]; then
            stall_line="$stall_line"$'\n'"    ⛔ TIKANMA: eşik aşıldı → bash scripts/stall_check.sh, sonra AGENTS.md §Yeniden planlama"
        fi
    fi
fi

if [ "$porcelain" -eq 1 ]; then
    printf 'NEXT_ID=%s\n' "${next_id:-YOK}"
    printf 'PROGRESS=%s\n' "$progress"
    printf 'DIRTY=%s\n' "$dirty"
    printf 'HEAD=%s\n' "$head_commit"
    printf 'ITEM=%s\n' "$item"
    printf 'STALL_STALE=%s\n' "$stall_stale"
    exit 0
fi

cat <<EOF
=== DURUM ===
HEAD     : $head_commit
Değişiklik: $dirty dosya $([ "$dirty" -eq 0 ] && echo '(temiz)' || echo '← önce bunları netleştir')
İlerleme : $progress
İlerleme saati:
$stall_line

=== SIRADAKİ İŞ: ${next_id:-TANIMSIZ} ===
${item:-  BACKLOG.md'de madde bulunamadı — kayıt hatası, scripts/check_tracking.sh'a bak}

=== BUILD AĞAÇLARI ===
$tree_report
=== NASIL İLERLENİR (AGENTS.md döngüsü) ===
  0) ⏱ İlerleme saati yukarıda: TIKANMA varsa kod yazma → bash scripts/stall_check.sh
     ve AGENTS.md §Yeniden planlama (1 saat kuralı)
  1) yukarıdaki maddenin 'sonraki:' alanını uygula (TDD: önce testi kırmızıya düşür)
  2) bash scripts/verify.sh          ← kanıt kapısı (kırmızıysa DONE yok)
  3) BACKLOG: maddeyi [x] + 'kanıt:' ile kapat; CHANGELOG + ilgili doküman
  4) bash scripts/advance_next.sh <B-XXX> "gerekçe"   ← işaretçiyi birlikte taşır
  5) git commit  →  tekrar: bash scripts/resume.sh

Sormadan yapılmaz (kök/sudo, ağ indirme, yıkıcı git, kapsam değişikliği): AGENTS.md
EOF
