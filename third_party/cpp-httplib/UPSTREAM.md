# cpp-httplib (vendored)

- Origin: https://github.com/yhirose/cpp-httplib
- Tag: `v0.70.0` (2026-12-05) — single-header C++ HTTP server/client library;
  MIT; no mandatory dependencies (OpenSSL/zlib support is compile-optional and
  stays OFF here — plain HTTP only). The REST JSON server (B-052, REQ-API-02)
  is built on it.
- Files taken: `httplib.h`, `LICENSE` (MIT)
  - httplib.h  sha256: `afeedaf2711c84793bfd09c9a20abf1b67747163f9b0be72f860e93de8ddba55`
  - LICENSE  sha256: `4b45cbe16d7b71b89ae6127e26e0d90a029198ca5e958ad8e3d0b8bbed364d8b`
  - Source: `https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.70.0/{httplib.h,LICENSE}`
- Patches: **none**. Download approved by the user on 2026-12-13 (AGENTS.md
  network boundary; the user's condition — small, single header — is met:
  one ~890 KB header, 25830 lines, header-only).
- Build: header-only, no link step; compiled with the locked `MO_CXX_STANDARD=17`.
- Usage rule: included ONLY from the REST server adapter (B-052). The core
  `maldds/` decision logic must not know httplib — a change in httplib must not
  affect decision behavior (the REST layer is an adapter over the frozen
  facade `include/momaldds/mo_maldds.h`, same discipline as the cJSON config
  adapter).