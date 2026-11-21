#!/bin/bash
# Portability smoke: cross-compile the core chain for Windows with MinGW-w64
# (B-004). Requires: dnf install mingw64-gcc (once, network). See DEPLOY.md.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."

if ! command -v x86_64-w64-mingw32-gcc >/dev/null; then
  echo "ERROR: mingw64-gcc not installed (sudo dnf install mingw64-gcc)" >&2
  exit 2
fi

cmake --preset mingw-cross
cmake --build --preset mingw-cross
echo "MINGW CROSS BUILD: PASS"