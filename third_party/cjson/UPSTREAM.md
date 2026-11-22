# cJSON (vendored)

- Orijin: https://github.com/DaveGamble/cJSON
- Tag: `v1.7.18` (2024-04) — ANSI C (C89) tek `.c`+`.h` çifti, bağımlılıksız, gömülüde
  yaygın; `mo_policy_config` (B-041) `mo_dds_router.json`'ı bununla çözer.
- Alınan dosyalar: `cJSON.c`, `cJSON.h`, `LICENSE` (MIT)
  - cJSON.c  sha256: `75c51de8fa40ac9d7a99319c6330719bd692eb81c0a869265f3d4c682533f9b9`
  - cJSON.h  sha256: `0578cc29132912edbc88f83207a8fc76e5db3db0605497e909a9384ef3cc474b`
  - LICENSE  sha256: `a36dda207c36db5818729c54e7ad4e8b0c6fba847491ba64f372c1a2037b6d5c`
  - Kaynak: `https://raw.githubusercontent.com/DaveGamble/cJSON/v1.7.18/{cJSON.c,cJSON.h,LICENSE}`
- Yamalar: **yok**. `ENABLE_CUSTOM_COMPILER_FLAGS=0` ile derlenir (kendi -O2/-Wall
  ayarlarını zorlamaz; bizim flag'lerimiz geçerli — bkz. `maldds/CMakeLists.txt`).
- Kullanım kuralı: yalnızca `maldds/mo_policy_config.c` (dolaylı). Karar mantığı
  (`mo_policy.c`) cJSON bilmez — config yükleme bir **adapter**'dır; cJSON'un
  değişmesi karar davranışını etkileyemez (testler `mo_policy_decide`'ı direkt kilitler).
