#!/usr/bin/env bash
# advance_next.sh — move the "next step" pointer WITHOUT creating drift.
#
# "SIRADAKİ İŞ" lives in BACKLOG.md and is repeated in PLAN.md. Edited by hand,
# those two disagree within a few commits (that is exactly the rot
# check_tracking.sh was written for). This script moves both together, refuses
# to point at a finished/nonexistent item, re-runs the guards, and rolls back
# if the result is red.
#
# Usage: advance_next.sh <B-XXX> ["kısa gerekçe"]
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BL="$ROOT/BACKLOG.md"
PL="$ROOT/PLAN.md"
id="${1:-}"
reason="${2:-}"

if ! printf '%s' "$id" | grep -qE '^B-[0-9]{3}$'; then
    echo "kullanım: advance_next.sh <B-XXX> [\"gerekçe\"]   (ör. advance_next.sh B-042 \"policy kaydı bitti\")" >&2
    exit 2
fi

if grep -qE '\[x\] \*\*'"$id"'\*\*' "$BL"; then
    echo "RED: $id zaten tamamlanmış ([x]) — işaretçi tamamlanmış işe taşınmaz." >&2
    exit 1
fi
if ! grep -qE '\[ \] \*\*'"$id"'\*\*' "$BL"; then
    echo "RED: $id BACKLOG.md'de açık madde olarak yok." >&2
    exit 1
fi

old=$(grep -m1 'SIRADAKİ İŞ' "$BL" | grep -oE 'B-[0-9]+' | head -1)
if [ "$old" = "$id" ]; then
    echo "NOT: sıradaki iş zaten $id — taşımaya gerek yok."
    exit 0
fi

bak_bl=$(mktemp); bak_pl=$(mktemp)
cp "$BL" "$bak_bl"; cp "$PL" "$bak_pl"
rollback() { cp "$bak_bl" "$BL"; cp "$bak_pl" "$PL"; echo "ROLLBACK yapıldı (guard kırmızı)."; }

# Only the FIRST id on each line is the pointer; the surrounding prose may
# legitimately mention other items (kabul kriteri vb.) — hence sub(), not gsub().
awk -v id="$id" 'BEGIN{p=0} !p && /SIRADAKİ İŞ/ {sub(/B-[0-9]+/, id); p=1} {print}' "$bak_bl" > "$BL"
awk -v id="$id" 'BEGIN{p=0} !p && /\*\*Sonraki iş: B-/ {sub(/B-[0-9]+/, id); p=1} {print}' "$bak_pl" > "$PL"

if ! bash "$ROOT/scripts/check_tracking.sh" > /tmp/advance_guard.$$.log 2>&1; then
    sed 's/^/    /' /tmp/advance_guard.$$.log
    rm -f /tmp/advance_guard.$$.log
    rollback
    exit 1
fi
rm -f /tmp/advance_guard.$$.log "$bak_bl" "$bak_pl"

echo "OK: sıradaki iş $old → $id${reason:+ ($reason)}"
cat <<EOF

Kalan İKİ el işi (script anlatıyı uydurarak yazmaz — uydurması daha kötü olurdu):
  1) BACKLOG.md "📍 NEREDEYİZ": SIRADAKİ İŞ paragrafının GEREKÇE + İLK ADIM metnini
     ve öncelik tablosundaki satır sırasını $id'ye göre güncelle.
  2) Maddeyi kapatırken: [x] + 'kanıt:' (komut + çıktı), CHANGELOG, ilgili doküman.

Doğrulama: bash scripts/check_tracking.sh | tail -1
EOF
