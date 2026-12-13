#!/usr/bin/env bash
# check_notices.sh — THIRD_PARTY_NOTICES.md must exist, cover every vendored
# component, carry every unique license text, and be wired into the packagers.
#
# Why: the deploy binaries statically link vendored code (CNES MAL stack,
# transport backends and their in-tree deps); MIT/BSD/Apache/MPL/EPL/BSL all
# require the notice + license text to travel with the distribution.
# REQ-LIC-01 (B-063): the notices file ships in the deploy package.
#
# Component list = VENDOR.md table + the 2026-12-13 audit of what actually
# compiles into the shipped static libs: PegTL, nlohmann-json and FileWatch
# are in-tree Fast DDS deps (DDSSQLFilter / xtypes json / rtps SystemInfo)
# that reach the binaries; optionparser/boost/android-ifaddrs do not.
# cpp-httplib (B-052, REST server) landed 2026-12-13 — download user-approved.
# When the next vendor lands, add it here AND to the notices file.
#
# Exit: 0 = ok, 1 = missing coverage or integration.
set -uo pipefail

ROOT="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
NOTICES="$ROOT/THIRD_PARTY_NOTICES.md"

if [ ! -f "$NOTICES" ]; then
    echo "NOTICES: FAILED — $NOTICES missing (REQ-LIC-01: must ship in the deploy package)"
    exit 1
fi

fail=0

# 1. Component coverage: every vendored source that can end up inside a
#    shipped binary needs its own section. A bare mention does NOT count (the
#    maintenance notes legitimately name not-yet-vendored candidates) — the
#    component must appear in a Component-summary table row or a #### heading.
components=(
    "CNES"          # libccsdsmo MAL stack (ccsdsmo_malc_plusdds/)
    "libzmq"        # ZeroMQ
    "czmq"
    "Cyclone DDS"
    "Fast DDS"
    "fastcdr"
    "Asio"
    "TinyXML2"
    "foonathan"
    "PegTL"         # taocpp — compiled into libfastdds.a
    "nlohmann"      # compiled into libfastdds.a (xtypes json serializers)
    "FileWatch"     # compiled into libfastdds.a (rtps / SystemInfo)
    "httplib"       # cpp-httplib — REST JSON server (B-052; download approved 2026-12-13)
    "compat"        # third_party/compat/ — in-house MSVC shim (B-004 / REQ-PORT-01)
    "spdlog"
    "Catch2"
    "cJSON"
)
for c in "${components[@]}"; do
    if ! grep -qiE "^\|[^|]*${c}|^####[^#]*${c}" "$NOTICES"; then
        echo "NOTICES: FAIL — no table row / #### heading for component: $c"
        fail=1
    fi
done

# 2. License texts present verbatim: one marker per unique license family +
#    the Cyclone NOTICE (Eclipse requires the notice to travel).
markers=(
    "Mozilla Public License Version 2.0"        # libzmq, czmq
    "Eclipse Public License - v 2.0"            # Cyclone DDS
    "Eclipse Distribution License - v 1.0"      # Cyclone DDS (BSD-3-style)
    "Notices for Eclipse Cyclone DDS"           # cyclonedds/NOTICE.md
    "Apache License"                            # Fast DDS, fastcdr
    "Version 2.0, January 2004"                 # Apache-2.0 body
    "Boost Software License"                    # Asio, PegTL, Catch2
    "Permission is hereby granted, free of charge"  # MIT family
    "provided 'as-is'"                          # zlib-style family
)
for m in "${markers[@]}"; do
    if ! grep -qF "$m" "$NOTICES"; then
        echo "NOTICES: FAIL — license text marker missing: $m"
        fail=1
    fi
done

# 3. Package integration: both packagers copy the file into the zip.
for s in scripts/package.sh scripts/package.ps1; do
    if ! grep -qF "THIRD_PARTY_NOTICES" "$ROOT/$s"; then
        echo "NOTICES: FAIL — $s does not copy THIRD_PARTY_NOTICES.md into the package"
        fail=1
    fi
done

if [ "$fail" -ne 0 ]; then
    echo "NOTICES: FAILED — notices file incomplete or not integrated (REQ-LIC-01)"
    exit 1
fi
echo "NOTICES: OK ($(wc -l < "$NOTICES") lines, $(grep -c '^## ' "$NOTICES") top sections)"
exit 0