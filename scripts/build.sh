#!/bin/bash
# One-shot Linux build via CMake presets (B-005). See DEPLOY.md.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."

PRESET=${1:-linux-x64}
cmake --preset "$PRESET"
cmake --build --preset "$PRESET"
cmake --install "build/$PRESET"
echo "OK: deploy/$PRESET"