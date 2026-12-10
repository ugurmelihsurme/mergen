# cJSON (vendored)

- Origin: https://github.com/DaveGamble/cJSON
- Tag: `v1.7.18` (2024-04) — ANSI C (C89) single `.c`+`.h` pair, dependency-free, common
  in embedded; `mo_policy_config` (B-041) parses `mo_dds_router.json` with it.
- Files taken: `cJSON.c`, `cJSON.h`, `LICENSE` (MIT)
  - cJSON.c  sha256: `75c51de8fa40ac9d7a99319c6330719bd692eb81c0a869265f3d4c682533f9b9`
  - cJSON.h  sha256: `0578cc29132912edbc88f83207a8fc76e5db3db0605497e909a9384ef3cc474b`
  - LICENSE  sha256: `a36dda207c36db5818729c54e7ad4e8b0c6fba847491ba64f372c1a2037b6d5c`
  - Source: `https://raw.githubusercontent.com/DaveGamble/cJSON/v1.7.18/{cJSON.c,cJSON.h,LICENSE}`
- Patches: **none**. Compiled with `ENABLE_CUSTOM_COMPILER_FLAGS=0` (it does not force its
  own -O2/-Wall settings; our flags apply — see `maldds/CMakeLists.txt`).
- Usage rule: only `maldds/mo_policy_config.c` (indirectly). The decision logic
  (`mo_policy.c`) does not know cJSON — config loading is an **adapter**; a change in
  cJSON must not affect decision behavior (the tests pin `mo_policy_decide` directly).