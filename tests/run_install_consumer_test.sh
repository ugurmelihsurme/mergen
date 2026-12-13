#!/usr/bin/env bash
# run_install_consumer_test.sh — B-061 packaging gate (REQ-DEPLOY-01).
#
# "Self-contained package" is not a property of the build tree; it is a
# property of what a CONSUMER can do with it. This script is that proof,
# run as a ctest in every configuration:
#
#   1. cmake --install the tree under test into a scratch prefix;
#   2. configure a fresh consumer project (tests/consumer/) that does
#      find_package(moMalDDS) + link moMalDDS::momaldds — the exact lines
#      DEPLOY.md promises;
#   3. build it and RUN the binary: the installed facade must work, not
#      merely exist (init/publish/poll/destroy through the frozen contract).
#
# Usage: run_install_consumer_test.sh <source-dir> <build-dir>
# Exit:  0 = the package is consumable; 1 = any step red (logs dumped).
set -uo pipefail

if [ "$#" -ne 2 ]; then
    echo "usage: $0 <source-dir> <build-dir>" >&2
    exit 2
fi
SRC="$1"
BUILD="$2"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

step() { # step <name> <log> <command...>
    local name="$1" log="$2"; shift 2
    if "$@" > "$log" 2>&1; then
        return 0
    fi
    echo "RED: $name (log: $log)" >&2
    tail -n 25 "$log" >&2
    return 1
}

PREFIX="$WORK/prefix"
step "install tree into scratch prefix" "$WORK/install.log" \
    cmake --install "$BUILD" --prefix "$PREFIX" || exit 1

# The consumer must find the package through the installed config alone —
# no source-tree hints, no CMAKE_PREFIX_PATH tricks beyond moMalDDS_DIR.
step "configure consumer (find_package)" "$WORK/configure.log" \
    cmake -S "$SRC/tests/consumer" -B "$WORK/consumer-build" \
        -DCMAKE_BUILD_TYPE=Release \
        -DmoMalDDS_DIR="$PREFIX/lib/cmake/moMalDDS" || exit 1

step "build consumer" "$WORK/build.log" \
    cmake --build "$WORK/consumer-build" || exit 1

# Shared-mode packages ship the runtime .so in lib/ (DEPLOY.md: "DLL/so files
# in shared mode"); the dynamic loader does not know that prefix, so the run
# proof puts it on the search path. Harmless in static mode — libmomaldds.a
# has no shared dependencies at all (frozen facade: libc only).
step "run consumer (installed facade)" "$WORK/run.log" \
    env "LD_LIBRARY_PATH=$PREFIX/lib" "$WORK/consumer-build/consumer" || exit 1

echo "consumer_install: OK (installed facade links and runs)"
exit 0