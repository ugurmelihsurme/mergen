# UPSTREAM — czmq (C binding for ZeroMQ)

- Origin: https://github.com/zeromq/czmq (GitHub tag archive)
- Version/tag: **v3.0.2** — CNES malzmq/maltcp are written against the czmq **3.x** API
  (zctx/zsocket/zloop/zpoller/zhash/zmsg). czmq 4.x REMOVED this API; the 3.0.8 release
  assets were taken off GitHub, so the newest existing tag of the 3.x series was taken
  (the 3.0.2→3.0.8 delta is patch level; the APIs malzmq uses exist in 3.0.2).
- Download URL: https://github.com/zeromq/czmq/archive/refs/tags/v3.0.2.tar.gz
- SHA256 (tag archive): `e56f8498daf70310b31c42669b2f9b753c5e747eafaff6d4fdac26d72a474b27`
  (re-downloaded and verified on 2026-11-22: `diff -rq` between the archive and the tree
  in the repo shows **only** the differences listed below — NO source file changes)
- Tree differences (vs the archive, complete list): 7 `.gitignore` files **removed** (root,
  bindings/qml, builds/msvc{,/vs2010,/vs2012}, include, packaging/nuget — upstream's own git
  metadata; the `czmq_selftest*` pattern was silently dropping `src/czmq_selftest.c`, which
  CMake requires unconditionally → a fresh clone could not configure with ZMQ; found on
  2026-11-22 and the file was re-added), `src/foreign/sha1/sha1.o` **removed** (build output
  that upstream accidentally shipped in the archive), `UPSTREAM.md` **added** (this file).
- License: MPL-2.0 (see LICENSE)
- Patches applied: NONE — integration lives in the top-level CMakeLists: FindZeroMQ cache
  short-circuit (ZEROMQ_INCLUDE_DIRS/ZEROMQ_LIBRARIES), ClangFormat module shim
- Build flags: BUILD_SHARED_LIBS comes from the parent project (OFF → libczmq.a)
- Consistency: `scripts/check_vendor_complete.sh` (ctest `vendor_complete`) audits that this
  tree is complete in git.