# CHANGELOG

## 2026-11-21 — Faz 0 tamamlandı (B-004 hariç)
- In-tree CMake zinciri kuruldu (B-001): `simpleFind` çağrıları `if(NOT TARGET ...)` ile guard'landı, `LibraryConfig.cmake` include dizinini PUBLIC BUILD_INTERFACE'a taşıdı, linkler PUBLIC'e çevrildi. Vendor kodundaki 3 gerçek hata düzeltildi: `malbinary_init_encode_functions2` typo'su, `malsplitbinary.c` içindeki duplike `malbinary_*uvarinteger*` sembolleri (static yapıldı), split decoder/encoder'daki eksik include'lar.
- Encoding roundtrip testi (B-002): `test/encoding` CMakeLists + `main.c` runner + eksik `encoding_library.h` üretildi; `ctest` %100 yeşil, exit 0.
- Build matrisi (B-003): static/Release ve shared/Debug yeşil.
- Preset + opsiyon iskeleti (B-005): `CMakePresets.json` (linux-x64 / linux-x64-shared / windows-x64 / mingw-cross), `MO_TRANSPORT_*` opsiyonları, `scripts/build.{sh,ps1}`, `check_cross_mingw.sh`, `toolchain-mingw64.cmake`; deploy ağacı `lib/` konvansiyonuyla `deploy/linux-x64/`.
- ⛔ B-004 BLOCKED: MinGW kurulumu root istiyor (`sudo dnf install mingw64-gcc` — kullanıcı bekleniyor).
- Dokümantasyon seti + takip (B-000). İlerleme: **24%**. Bkz. [BACKLOG.md](BACKLOG.md).

## 2026-11-21 — Faz 0 başlangıcı
- Dokümantasyon seti oluşturuldu ve karşılıklı linklendi (B-000 ✅ / REQ-DOC-01).
- Tanı: in-tree build, `simpleFind` install-prefix bootstrap döngüsüne takılıyor → B-001 (CMake guard + PUBLIC include zinciri) başlatıldı.
- Kararlar kilitlendi: statik varsayılan, maltcp Windows'ta kapalı, libsodium kapalı, Cyclone-first. Bkz. [PLAN.md](PLAN.md#kararlar-kilitli).
