#!/bin/bash
# Portability smoke: cross-compile the core chain for Windows with MinGW-w64
# (B-004). Requires (once, network): sudo dnf install mingw64-gcc-c++ mingw64-libstdc++
# — mingw64-gcc alone is C only and cannot build maldds/mo_log_spdlog.cpp.
# See DEPLOY.md.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."

missing=0
for tool in x86_64-w64-mingw32-gcc x86_64-w64-mingw32-g++ x86_64-w64-mingw32-windres; do
  if ! command -v "$tool" >/dev/null; then
    echo "ERROR: $tool not found" >&2
    missing=1
  fi
done
if [ "$missing" -ne 0 ]; then
  echo "Install the Windows cross toolchain: sudo dnf install mingw64-gcc-c++ mingw64-libstdc++" >&2
  exit 2
fi

cmake --preset mingw-cross
cmake --build --preset mingw-cross
echo "MINGW CROSS BUILD: PASS"