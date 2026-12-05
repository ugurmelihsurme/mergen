# VENDOR — 3. parti bağımlılık envanteri

> Üst doküman: [PLAN.md](PLAN.md) · Kural: build internet görmez; her kaynak kendi LICENSE'ı ile gelir. Lisans özeti deploy paketindeki `THIRD_PARTY_NOTICES.md`'e derlenir (B-063).

| Kaynak | Sürüm | Lisans | Amaç | Durum / Not |
|---|---|---|---|---|
| CNES libccsdsmo (mal, malattributes, malutil(clog), malbinary, malsplitbinary, malzmq, maltcp, malactor) | 2016 kopya | MIT | CCSDS MO çekirdeği | ✅ repoda (`ccsdsmo_malc_plusdds/`); `maltcp` Windows'ta kapalı (pthread) |
| ZeroMQ (libzmq) | 4.3.5 | MPL-2.0 | `malzmq` transport | ✅ B-010 `third_party/libzmq/` (sha256 doğrulandı); statik, WS/DRAFTS kapalı; CURVE/libsodium yok (varsayılan OFF) |
| czmq | **3.0.2** | MPL-2.0 | CNES transportlarının ortak C binding'i | ✅ B-010 `third_party/czmq/` — **3.x şart** (zctx/zsocket; 4.x sildi), 3.0.8 asset'leri GitHub'da yok → v3.0.2 tag archive; bkz. `third_party/czmq/UPSTREAM.md` |
| Eclipse Cyclone DDS | **0.10.5** | EPL-2.0 OR BSD-3-Clause | Cyclone backend | ✅ B-020 `third_party/cyclonedds/` (15 MB / 1033 dosya, budama listesi dahil `UPSTREAM.md`; sha256 `ec3ec898…821848`) — **hiçbir vendor dosyası düzenlenmedi**: entegrasyon kök CMakeLists'te dizin-kapsamlı değişkenlerle (`BUILD_IDLC/DDSPERF/TESTING/EXAMPLES/DOCS=OFF`, `ENABLE_SECURITY/LTO/WERROR=OFF`, `CMAKE_SKIP_INSTALL_RULES=ON`; CMP0077 → CACHE zehirlenmez); opsiyon `MO_TRANSPORT_DDS_CYCLONE` varsayılan OFF; preset `linux-x64-cyclone`; **build'da idlc/Java codegen yok** — topic descriptor `maldds/gen/mo_payload.[ch]`, vendored idlc 0.10.5 ile bir kez üretildi ve birinci-parti kaynak olarak commit'li (bkz. `maldds/gen/README.md`; PLAN Kararlar #6) |
| eProsima Fast DDS + fastcdr + foonathan_memory | seçilecek | Apache-2.0 | FastDDS backend | ⏳ B-030 (en ağır; opsiyon kapalıysa derlenmez) |
| cpp-httplib | seçilecek | MIT | REST facade (Faz 3) | ⏳ B-052 (tek header, `third_party/`) |
| spdlog | **1.14.1** | MIT | Yapısal loglama adapter'ı (B-070): seviye/sink/rotasyon/dağıtım | ✅ `third_party/spdlog/` — **header-only**, sadece `include/` + LICENSE + UPSTREAM.md; `SPDLOG_HEADER_ONLY`, harici fmt yok, install adımı yok |
| Catch2 | **2.13.10** | BSL-1.0 | Unit test framework'ü (B-070 ve sonrası) | ✅ `third_party/catch2/` — **single-header** (`single_include/catch2/catch.hpp`); v3'e geçiş tabanı C++14 yapar, o yüzden v2 |
| cJSON | **1.7.18** | MIT | `config/mo_dds_router.json` çözümlemesi (B-041) | ✅ `third_party/cjson/` — ANSI C, bağımlılıksız `cJSON.c`+`cJSON.h`; `mo_dds` içine **doğrudan derlenir** (yamalanmaz, kendi flag'lerini zorlamaz); sha256'lar `third_party/cjson/UPSTREAM.md`'de |
| `third_party/compat/` | yerli | MIT | MSVC shim: `sys/time.h`, `unistd` ayrıştırmaları | ⛔ B-004 bloklu — `third_party/compat/` henüz yok; blokör MinGW C++ derleyicisi (`mingw64-gcc-c++`) |

## Kurallar
1. Vendor edilen her dizine `UPSTREAM.md` konur: orijin URL, tag/commit, alınan tarih, uygulanan yamalar (patch dosyası olarak yanına).
2. System package **linklenmez** (Fedora'daki libzmq.so.5 vb. kullanılmaz) — her zaman `third_party` kaynağından build edilen hedefe bağlanır.
3. Derleme bayrakları bu tabloda tutulur; bayrak değişimi VENDOR.md revizyonu gerektirir.
4. `maltcp`/`malactor` derlemeye dahil edilmez (varsayılan opsiyon kapalı) — pthread/actor bağımlılığını yaymamak için.
5. Vendor CMake'ine dokunmak yerine **entegrasyon noktalarında** shim kullanılır (hiçbir vendor dosyası editlenmedi):
   - `cmake/mod-shim/ClangFormat.cmake`: libzmq+czmq `clang-format` hedef çakışması (no-op gölge modül)
   - `ZEROMQ_INCLUDE_DIRS`/`ZEROMQ_LIBRARIES` cache short-circuit: czmq'nin pkg-config tabanlı FindZeroMQ'su yerine in-tree hedef
   - `cmake/CTestCustom.cmake`: vendor testlerinin (czmq_selftest) ctest'ten yok sayılması
   - `CMAKE_POLICY_VERSION_MINIMUM 3.5`: CMake 4.x ↔ 2015-era vendor CMake uyumu
6. **Header-only vendor** (spdlog, Catch2, cpp-httplib) `add_subdirectory` ile **derlenmez**: sadece `target_include_directories(... PRIVATE third_party/<x>/include)` ile kullanılır. Deploy paketinde derlenecek/taşınacak bir şey üretmez, `install()` adımı yoktur.
7. **C++ tabanı iki katmandadır:** vendor (`ccsdsmo_malc_plusdds/*`) kendi `CMAKE_CXX_STANDARD 11`'ında kalır; bizim kaynaklarımız (`maldds`, `tests`, `demo`) `MO_CXX_STANDARD` ile derlenir (varsayılan **17**, kapalı ağdaki eski MSVC için **14**). Kaynak: `CMakeLists.txt` başlığı; deploy tablosu: [DEPLOY.md](DEPLOY.md).
8. **Vendor ağacı değişmezi:** `third_party/` altındaki **her** kaynak dosya git'te izli olmalıdır (derleme çıktıları hariç). Kural gerekçesi: iki gerçek sessiz-düşme vakası bulundu (2026-11-22) — kök `.gitignore`'daki `core` kalıbı Cyclone'un `src/core/` dizinini (427/1034 dosya), czmq'nin kendi `.gitignore`'undaki `czmq_selftest*` kalıbı CMake'in koşulsuz istediği `src/czmq_selftest.c`'yi yutmuştu; ikisi de mevcut build'lerde görünmezdi çünkü dosyalar diskte duruyordu — bozulma yalnızca **taze clone**'da ortaya çıkardı (air-gap sözleşmesi = clone + derleyici). Bu nedenle: (a) ignore kalıpları core-dump için köke sabitlenir (`/core`), (b) vendor dizinlerindeki upstream `.gitignore`'ları kaldırılır (git metadata'sıdır, kaynak değil), (c) `scripts/check_vendor_complete.sh` (ctest `vendor_complete`) disk↔git eşitsizliğini kırmızı yapar.
