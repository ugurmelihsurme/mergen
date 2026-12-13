#!/bin/bash
# One-shot deploy package (B-061, REQ-DEPLOY-01): build + install via the
# preset, then zip deploy/<preset>/ to deploy/mo_maldds-<ver>-<preset>.zip.
#
# The version is read back from the INSTALLED moMalDDSConfigVersion.cmake —
# single source of truth stays project(... VERSION ...) in the top
# CMakeLists.txt. Usage: ./scripts/package.sh [preset]   (default linux-x64)
# See DEPLOY.md.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."

PRESET=${1:-linux-x64}
DEST="deploy/$PRESET"

# 0. Clean prefix. `cmake --install` never removes pre-existing files, so a
#    deploy tree with accumulated history (measured 2026-12-13: a Nov-21
#    pre-B-061 era install left `bin/bar` + the MAL libs/headers/configs in
#    deploy/linux-x64/) would leak stale contents into the zip. The package
#    must be exactly what the CURRENT build installs — nothing more.
rm -rf "$DEST"

# 1. configure + build + install — build.sh is the single source of truth
#    for that flow (same three commands as the daily build).
./scripts/build.sh "$PRESET"

# 2. Version from the installed config file (write_basic_package_version_file
#    output: set(PACKAGE_VERSION "x.y.z")).
VERSION_FILE="$DEST/lib/cmake/moMalDDS/moMalDDSConfigVersion.cmake"
if [ ! -f "$VERSION_FILE" ]; then
    echo "RED: $VERSION_FILE missing — install surface incomplete?" >&2
    exit 1
fi
VER=$(sed -n 's/^[[:space:]]*set(PACKAGE_VERSION "\([^"]*\)").*/\1/p' "$VERSION_FILE" | head -1)
if [ -z "$VER" ]; then
    echo "RED: could not read PACKAGE_VERSION from $VERSION_FILE" >&2
    exit 1
fi

# 3. Package-root extras. They do not all exist yet (THIRD_PARTY_NOTICES.md
#    is B-063); whatever is present joins the package, the rest is skipped
#    silently — no edit here needed when they land.
for extra in THIRD_PARTY_NOTICES.md README_LINUX.txt README_WINDOWS.txt; do
    if [ -f "$extra" ]; then
        cp -f "$extra" "$DEST/"
    fi
done

# 4. Zip. Contents sit at the ZIP ROOT (include/ lib/ bin/ config/ models/
#    ...), so `unzip -d <empty-dir>` yields the package tree directly —
#    that is what DEPLOY.md tells consumers to do.
ZIP="deploy/mo_maldds-$VER-$PRESET.zip"
rm -f "$ZIP"
(cd "$DEST" && zip -q -r "../mo_maldds-$VER-$PRESET.zip" .)

echo "OK: $ZIP ($(du -h "$ZIP" | cut -f1))"