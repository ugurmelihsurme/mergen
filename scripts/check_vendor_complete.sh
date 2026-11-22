#!/usr/bin/env bash
# check_vendor_complete.sh — every file under third_party/ must be tracked by git.
#
# Why: the air-gapped promise is "clone + compiler = build". An ignore rule can
# silently drop vendor sources, and the build still works here because the files
# exist on disk. Two real cases were found on 2026-11-22:
#   * root .gitignore pattern `core` swallowed third_party/cyclonedds/src/core/
#     (427 of 1034 files)
#   * czmq's own .gitignore pattern `czmq_selftest*` swallowed src/czmq_selftest.c,
#     which czmq/CMakeLists.txt:228 requires unconditionally  -> fresh clone could
#     not even configure with MO_TRANSPORT_ZMQ=ON
# Both were invisible to every build we had run. This script makes the invariant
# "vendored tree == committed tree" a test failure instead of a fresh-clone surprise.
#
# Compiler outputs are excluded on purpose (they are build results, not sources).
# Skips with success when there is no git checkout (e.g. a source tarball).
#
# Exit: 0 = complete (or not a git repo), 1 = vendor files missing from git.
set -uo pipefail

ROOT="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
TP="$ROOT/third_party"

[ -d "$TP" ] || { echo "VENDOR: no third_party/ to check"; exit 0; }
if ! git -C "$ROOT" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    echo "VENDOR: not a git checkout — completeness check skipped"
    exit 0
fi

# Regenerate-able artifacts: never part of a vendor snapshot.
PRUNE=( -name '*.o' -o -name '*.obj' -o -name '*.a' -o -name '*.so' -o -name '*.so.*'
        -o -name '*.dylib' -o -name '*.dll' -o -name '*.lib' -o -name '*.exp'
        -o -name '*.pdb' -o -name '*.log' -o -name 'CMakeCache.txt' )

missing_total=0
for dir in "$TP"/*/; do
    name=$(basename "$dir")
    on_disk=$(find "$dir" -type f \( "${PRUNE[@]}" \) -prune -o -type f -print \
              | sed "s|^$ROOT/||" | sort)
    tracked=$(git -C "$ROOT" ls-files -- "$dir" | sort)
    missing=$(comm -23 <(printf '%s\n' "$on_disk") <(printf '%s\n' "$tracked") | grep -c . || true)
    lost=$(comm -13 <(printf '%s\n' "$on_disk") <(printf '%s\n' "$tracked") | grep -c . || true)

    if [ "$missing" -ne 0 ] || [ "$lost" -ne 0 ]; then
        printf 'FAIL: %s: %s dosya diskte ama gitte DEGIL; %s dosya gitte ama diskte yok\n' \
               "$name" "$missing" "$lost"
        comm -23 <(printf '%s\n' "$on_disk") <(printf '%s\n' "$tracked") | head -10 | sed 's/^/    diskte-eksik: /'
        comm -13 <(printf '%s\n' "$on_disk") <(printf '%s\n' "$tracked") | head -10 | sed 's/^/    diskte-yok:   /'
        missing_total=$((missing_total + missing + lost))
    fi
done

if [ "$missing_total" -ne 0 ]; then
    echo "VENDOR: FAILED — vendor tree and git disagree (air-gapped build would break)."
    echo "        Fix: git add -f <dosyalar>  (vendor snapshot must be complete)"
    exit 1
fi

count=$(find "$TP" -type f \( "${PRUNE[@]}" \) -prune -o -type f -print | wc -l)
echo "VENDOR: OK ($count vendored file tracked)"
exit 0
