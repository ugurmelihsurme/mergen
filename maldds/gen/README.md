# maldds/gen — one-shot IDL-generated C code (B-021)

`mo_payload.[ch]` were generated **once** with the vendored idlc 0.10.5 and are
committed as our own source. The build pipeline never runs idlc (the "no
codegen in the build" lock, PLAN §Kararlar — refinement recorded 2026-11-30:
the 0.10.5 C API takes an IDL-generated `dds_topic_descriptor_t` for
`dds_create_topic`, and no hand-written descriptor is possible, so the
artifact is vendored instead of generated at build time).

- Source IDL: [`idl/mo_payload.idl`](../../idl/mo_payload.idl)
  (`module MoDDS { struct Payload { sequence<octet> data; }; };`)
- Generator: `third_party/cyclonedds` idlc, Cyclone DDS **V0.10.5**
  (see the banner idlc prints into the files)
- Regenerate (deterministic; two consecutive runs diff clean — B-021
  evidence):
  ```
  cmake -S third_party/cyclonedds -B build-idlc -DBUILD_IDLC=ON -DBUILD_TESTING=OFF \
    -DBUILD_EXAMPLES=OFF -DBUILD_DDSPERF=OFF -DENABLE_SECURITY=OFF -DWERROR=OFF \
    -DCMAKE_BUILD_TYPE=Release
  cmake --build build-idlc --target idlc -j4
  ./build-idlc/bin/idlc -l c -o maldds/gen idl/mo_payload.idl
  ```
- Scope: the topic type is the opaque MO payload envelope
  (`sequence<octet>`). No CCSDS MO IDL is ever processed; no Java.
