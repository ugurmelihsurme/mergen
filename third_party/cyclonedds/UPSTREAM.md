# Eclipse Cyclone DDS — vendored source

| | |
|---|---|
| Orijin | https://github.com/eclipse-cyclonedds/cyclonedds |
| Tag | `0.10.5` (0.10 hattının son sürümü; 11.x bilinçli olarak **seçilmedi** — kapalı ağ hedefinde davranış/kabiliyet sürprizi istemiyoruz) |
| Alındığı kaynak | `https://github.com/eclipse-cyclonedds/cyclonedds/archive/refs/tags/0.10.5.tar.gz` (release **asset'i yok**, tag archive kullanıldı — czmq 3.0.2 ile aynı durum) |
| sha256 (arşiv) | `ec3ec898c52b02f939a969cd1a276e219420e5e8419b21cea276db35b4821848` |
| Arşiv boyutu | 6 982 715 B |
| Alındığı tarih | 2026-11-22 |
| Lisans | EPL-2.0 OR BSD-3-Clause (`LICENSE`, `NOTICE.md` korundu) → `THIRD_PARTY_NOTICES.md` (B-063) |
| Backlog | [B-020](../../BACKLOG.md#b-020) |

## Uygulanan yamalar
**Yok.** Hiçbir vendor dosyası düzenlenmedi (VENDOR.md kural 5). Entegrasyon, kök
`CMakeLists.txt` içindeki dizin-kapsamlı değişkenlerle yapılır (aşağıda).

## Ağaçtan çıkarılan yollar (budama)
Arşiv içeriği **olduğu gibi** kopyalandı; yalnız build'i etkilemeyen ve CMake'in
koşullu/kapsamsız olarak hiçbir yerinden referans verilmeyen yollar alınmadı
(15 MB / 1033 dosya):

| Yol | Neden |
|---|---|
| `docs/dev`, `docs/manual` (5.5 MB) | `docs/CMakeLists.txt` **korundu** (koşulsuz `add_subdirectory(docs)` bunu gerektirir); içerik yalnız `BUILD_DOCS=ON` + Sphinx ister — kapalı ağda kurulu değil |
| `examples/` | `if(BUILD_EXAMPLES)` (varsayılan OFF) arkasında |
| `fuzz/` | yalnız `LIB_FUZZING_ENGINE` ortam değişkeni tanımlıyken ekleniyor |
| `.azure/`, `azure-pipelines.yml`, `.codecov.yml`, `WiX/`, `.gitignore`, `.gitmodules` | CI/paketleme aracıları; CMake referansı doğrulandı (yok). `.gitmodules` boş — alt modül yok, eksik içerik riski yok |

## Bu projede nasıl derleniyor
Kök `CMakeLists.txt`, `MO_TRANSPORT_DDS_CYCLONE=ON` iken (varsayılan **OFF**):

```cmake
set(BUILD_IDLC OFF)        # IDL derleyici kullanılmıyor → Java/codegen bağımlılığı yok
set(BUILD_DDSPERF OFF)     # ölçüm aracı değil, kütüphane istiyoruz
set(BUILD_TESTING OFF)     # vendor testleri değil bizim ctest setimiz koşar
set(ENABLE_SECURITY OFF)   # kimlik/şifre katmanı kapsam dışı (air-gap, gereksiz bağımlılık)
set(ENABLE_LTO OFF)        # deterministik + hızlı link
set(WERROR OFF)            # bizim derleyici uyarı politikamız vendor koduna taşınmaz
set(CMAKE_SKIP_INSTALL_RULES ON)  # paketleme kararı bizde (B-061)
add_subdirectory(third_party/cyclonedds)
```

`CMP0077` (CMake ≥3.13, vendorun kendi `cmake_minimum_required(VERSION 3.16)`'sı ile NEW)
sayesinde bunlar **dizin-kapsamlı normal değişkenlerdir**: CACHE'i zehirlemez, bizim
`BUILD_TESTING`/ctest davranışımıza dokunmaz.

## Doğrulanan taban (2026-11-22, GCC 16 / CMake 4.x, Linux x86-64, statik Release)
- İzole ham ağaç: configure rc=0, build rc=0, **0 `error:`**, 2 uyarı; `libddsc.a` 2.2 MB
- `nm libddsc.a` → `T dds_create_participant` (C API gerçekten tanımlı)
- Derleme süresi: ~60 sn (`-j$(nproc)`)

## Kullanım kararı (B-021 için bağlayıcı)
**`idlc` kullanılmayacak.** DDS Topic'i elle tanımlı opak `octet sequence` olacak; MAL
başlık+gövde zaten kendi binary encoding'ine (malbinary/malsplitbinary) sahip, DDS-XTypes
kod üretimi bu mimaride ikinci bir serileştirme katmanı demek. Böylece Java ve codegen
bağımlılığı repoya girmiyor (air-gap kuralı).
