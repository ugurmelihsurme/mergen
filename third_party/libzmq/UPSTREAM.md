# UPSTREAM — libzmq

- Origin: https://github.com/zeromq/libzmq (official release tarball)
- Version/tag: v4.3.5
- Download URL: https://github.com/zeromq/libzmq/releases/download/v4.3.5/zeromq-4.3.5.tar.gz
- SHA256: 6653ef5910f17954861fe72332e68b03ca6e4d9c7160eb3a8de5a5a913bfab43
- Retrieved: 2026-11-21
- License: MPL-2.0 (see LICENSE.txt)
- Patches applied: NONE
- Build flags (via the top-level CMakeLists): BUILD_SHARED=OFF, ENABLE_LIBSODIUM=OFF,
  WITH_TLS=OFF, ENABLE_WS=OFF, BUILD_TESTS=OFF, WITH_PERF_TOOL=OFF
  (CURVE encryption deliberately off — see ../../../VENDOR.md rules)