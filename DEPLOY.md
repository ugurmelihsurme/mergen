# DEPLOY — kapalı ağ / sadece-derleyici senaryosu

> Üst doküman: [PLAN.md](PLAN.md) · Vendor envanteri: [VENDOR.md](VENDOR.md) · Durum: Faz 3 ile olgunlaşır, iskelet Faz 0'dan beri geçerlidir.

## Build (geliştirici tarafı)
```bash
# Linux — bugün çalışan komut (paket adımı B-061 ile gelecek)
./scripts/build.sh                          # configure + build
cmake --install build --prefix deploy/linux-x64   # deploy ağacını kurar
```
```bash
# Zip paketleme: ⏳ B-061 — scripts/package.sh/ps1 henüz yazılmadı
# (bu satır geldiğinde: deploy/<platform> → mo_maldds-<ver>-<platform>.zip)
```
```powershell
# Windows (VS2022 x64 native prompt veya pwsh)
.\scripts\build.ps1 -Config Release   # preset: windows-x64 → deploy\windows-x64\
```
Önkoşul: **sadece derleyici + CMake ≥3.17**. İnternet erişimi gerekmez (tüm bağımlılıklar `third_party/`de, [VENDOR.md](VENDOR.md)).

## Deploy paketi içeriği (`deploy/<platform>/`)
```
include/momaldds/   # facade public headerları
lib/                # statik libler (varsayılan) + cmake/moMalDDS/*.cmake (find_package)
bin/                # demo exe'ler; shared modda DLL/so dosyaları
config/             # mo_dds_router.json
models/             # TestArea.xml vb.
THIRD_PARTY_NOTICES.md
README_{WINDOWS,LINUX}.txt
```

## Tüketici entegrasyonu
1. **find_package:** `find_package(moMalDDS REQUIRED PATHS <deploy>/<platform>/lib/cmake)` → `target_link_libraries(app PRIVATE moMalDDS::momaldds)`
2. **Drop-in:** include/lib yollarını doğrudan göster.
3. **NiFi:** REST JSON (`POST /v1/messages`, `GET /v1/streams/{topic}/poll`, `GET /v1/stats`) — InvokeHTTP/GetHTTP processorları ile (Faz 3).

## Doğrulama (deploy kanıtı — backlog'a bağlanır)
- [x] **Vendor bütünlüğü:** `scripts/check_vendor_complete.sh` (ctest `vendor_complete`) — `third_party/` altındaki her dosya git'te; ignore kuralı sessizce vendor kaynağı düşüremez (2026-11-22'de iki gerçek vaka bulundu, VENDOR.md kural 8)
- [x] **Taze clone build (ağ açık):** `git clone` → `cmake -S . -B bz -DMO_TRANSPORT_ZMQ=ON` + build + ctest **rc=0**; aynısı `-DMO_TRANSPORT_DDS_CYCLONE=ON` için **rc=0** (`libddsc.a` dahil), 2026-11-22
- [ ] Clean checkout + network namespace/air-gap benzetimi → build başarılı (B-062: `unshare -n` ve Windows MinGW smoke kaldı)
- [ ] Zip'ten çıkan demo çalışıyor + `/v1/stats` JSON dönüyor (B-052/B-061)

## Windows notları
- `maltcp` varsayılan kapalı; `sys/time.h` vb. için `third_party/compat/` shim (⛔ B-004 bloklu: MinGW C++ derleyicisi için `sudo dnf install mingw64-gcc-c++ mingw64-libstdc++`).
- MinGW cross-compile smoke: `./scripts/check_cross_mingw.sh` (Fedora `mingw64-gcc-c++` paketi ile) — Windows makinesi olmadan portability regresyonu yakalar.
