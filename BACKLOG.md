# BACKLOG — mo_dds_app

> Plan: [PLAN.md](PLAN.md) · Gereksinimler: [REQUIREMENTS.md](REQUIREMENTS.md) · Değişiklikler: [CHANGELOG.md](CHANGELOG.md)

## İlerleme: 12/24 → **50%** (Faz0 5/6 ▓▓▓▓▓▓▓▓▓░ · Faz1 5/5 ▓▓▓▓▓▓▓▓▓▓ · Gözlem 1/1 ▓▓▓▓▓▓▓▓▓▓ · Faz2 1/7 ░ · Faz3 0%) · 1 BLOCKED (B-004)

Skor = tamamlanan madde / toplam madde. Her `[x]` kanıt linki taşır. Son güncelleme: 2026-11-22.

## Faz 0 — Temel zincir + vendor altyapısı  [4/6]
- <a id="b-000"></a>- [x] **B-000** Dokümantasyon seti (PLAN/REQUIREMENTS/ARCHITECTURE/DEPLOY/VENDOR/CHANGELOG, karşılıklı linkli) → REQ-DOC-01 · *kanıt: bu dosyalar, 2026-11-21*
- <a id="b-001"></a>- [x] **B-001** In-tree CMake: `simpleFind` guard'ları + PUBLIC BUILD_INTERFACE include zinciri; `mal`, `malbinary`, `malsplitbinary` derlenir → REQ-BUILD-01 · *kanıt: `cmake --preset linux-x64 && cmake --build` → libmal/malbinary/malsplitbinary.a üretildi (vendor bug düzeltmeleri: `malbinary_init_encode_functions` isim typo'su, malsplitbinary duplike static helper'lar, eksik include'lar), 2026-11-21*
- <a id="b-002"></a>- [x] **B-002** `test/encoding` CMakeLists + runner; roundtrip testi exit 0 → REQ-BUILD-02 · *kanıt: `ctest` → "malbinary_roundtrip Passed" (%100), `testencoding` stdout "ENCODING TEST: PASS", exit 0; split encode varint boyutları doğrulandı (örn. uint 127→1B), 2026-11-21. Not: `file_encoding.c` şimdilik derlemeye dahil değil (kapsam dışı, Faz 1'de ele alınacak)*
- <a id="b-003"></a>- [x] **B-003** Statik+shared, Release+Debug matrisi yeşil → REQ-BUILD-03 · *kanıt: preset `linux-x64` (static/Release) + `build-shared` (shared/Debug) build ve testleri PASS; `cmake --install` deploy ağacı kuruyor, 2026-11-21*
- <a id="b-004"></a>- [ ] **B-004** `third_party/compat/` MSVC shim + MinGW cross-compile smoke (temel zincir) → REQ-PORT-01 · **⛔ BLOCKED (2026-11-22 netleşti):** kurulu `mingw64-gcc` **sadece C** derleyicisi veriyor (`x86_64-w64-mingw32-g++` yok). Cross-build C++ da istiyor (`maldds/mo_log_spdlog.cpp`), yani eksik paket: `sudo dnf install mingw64-gcc-c++ mingw64-libstdc++` — ardından `./scripts/check_cross_mingw.sh`. Toolchain (`cmake/toolchain-mingw64.cmake`) ve komut hazır; gcc 16.2 → `MO_CXX_STANDARD=17` sorunsuz.*
- <a id="b-005"></a>- [x] **B-005** Üst CMakeLists'e transport opsiyon iskeleti (MO_TRANSPORT_ZMQ/DDS_*) + CMakePresets.json + build scriptleri → REQ-DEPLOY-01 (zemin) · *kanıt: `cmake --preset linux-x64 && cmake --build --preset && cmake --install` uçtan uca FLOW=0; `lib/` konvansiyonu preset'te sabitlendi (Fedora lib64 varyansı kapatıldı), 2026-11-21*

## Faz 1 — ZMQ + backend vtable  [0/5]
- <a id="b-010"></a>- [x] **B-010** libzmq 4.3.5 + czmq vendor + in-tree build (add_subdirectory; libsodium/CURVE/WS kapalı) → REQ-VEND-01, REQ-DEP-01 · *kanıt: `-DMO_TRANSPORT_ZMQ=ON` ile `libzmq.a`+`libczmq.a` üretildi, ctest yeşil. **Önemli bulgu:** CNES malzmq/maltcp **czmq 3.x** API'si kullanıyor (zctx/zsocket); czmq 4.x sildi, 3.0.8 asset GitHub'da yok → **v3.0.2 tag archive** alındı (sha `czmq-3.0.2`). Vendor CMake'ine dokunmadan 4 shim (mod-shim/ClangFormat, ZEROMQ cache short-circuit, CTestCustom, policy floor). Bkz. [VENDOR.md](VENDOR.md). 2026-11-21*
- <a id="b-011"></a>- [x] **B-011** `malzmq` CMakeLists + derleme → REQ-DEP-01 · *kanıt: `libmalzmq.a` üretildi (77 `malzmq_` sembolü); eksik `malzmq_library.h` (mal/malbinary/zmq/czmq + `byte` typedef) ve `malzmq.h` opaque typedef'leri (`malzmq_header_t`/`malzmq_ctx_t`) restore edildi; `$<BUILD_INTERFACE>` ile export-set temiz. ctest yeşil, 2026-11-21*
- <a id="b-012"></a>- [x] **B-012** `include/momaldds/backend_ops.h` vtable; ZMQ ilk backend olarak sarar → REQ-ARCH-01, REQ-DEP-01 · *kanıt: `backend_ops.h` + `maldds/backend_registry.c` + `maldds/backend_zmq.c` (libmo_dds.a); `--map` service→port URI mapping eklendi (malzmq'ın varsayılan tek-port eşlemesi çok-süreçli yönlendirmeyi kendine geri döndürüyordu; remote PTP artık haritadan, bind portu `MO_ZMQ_BIND_PORT`'tan). Statlar backend sarmalayıcısında. 2026-11-21*
- <a id="b-013"></a>- [x] **B-013** pubsub_app 2-süreç demosu (config ile transport seçer) → REQ-FUNC-01 · *kanıt: `demo/mo_pubsub_demo` (broker/publisher/subscriber rolleri ayrı süreçler, `--backend zmq --map URI=PORT`); uç uca test: broker 8 etkileşim (register/publish_register/publish), publisher PUBLISH MSG, subscriber NOTIFY alındı ve testupdate gövdesi çözüldü (`src_uri`, `firstsubkey=MY FirstSubkey`). Eksik `malactor` kütüphanesi (CMakeLists + malactor_library.h + opaque typedef) ve testarea snapshot'ındaki kayıp typedef/prototipler restore edildi. Her iki build ağacında ctest %100. 2026-11-21*
- <a id="b-014"></a>- [x] **B-014** invoke_app demosu → REQ-FUNC-02 · *kanıt: `demo/mo_invoke_demo` (provider/consumer ayrı süreçler, `MO_ZMQ_BIND_PORT` + `--map`); 2026-11-22 taze çalıştırma: consumer `testinvoke_ack: 2, 0` → `testinvoke_response: 3, 0` → "Consumer done.", provider "Provider done." (INVOKE→ACK→RESPONSE zinciri ZMQ üzerinden). **Not:** aynı taban portu `--map`'siz vermek trafiği kendine geri döndürür — çok süreçli kurulum zorunlu olarak harita taşır (bkz. ARCHITECTURE §B-012).*

## Gözlemlenebilirlik (talep: sağlam loglama + SIEM)  [1/1]
- <a id="b-070"></a>- [x] **B-070** Yapısal loglama: saf C API (`mo_log.h`) + wire-format katmanı + spdlog adapter; JSON ve RFC 5424 UDP/TCP sink'leri; env konfig; birim testler + canlı doğrulama → REQ-LOG-01 · *kanıt: `ctest` → 25 test / 211 assertion PASS (JSON şeması, kaçışlar, **rezerv-anahtar regresyonu**, RFC 5424 PRI/NIL/SD). `scripts/check_logging.sh` arka arkaya 2 koşuda rc=0: 12 JSONL kayıt "no duplicate keys" + UDP collector'a 4 kayıt `[mo@32473]` teslim. Doküman: [docs/MO_LOG.md](docs/MO_LOG.md). Komutlar: `cmake --build build-zmq && ctest && bash scripts/check_logging.sh`, 2026-11-22*

## Faz 2a — Cyclone backend  [0/2]
- <a id="b-020"></a>- [ ] **B-020** cyclonedds kaynağı vendor + derleme → REQ-VEND-01
- <a id="b-021"></a>- [ ] **B-021** `maldds_core` (message→payload mapping) + Cyclone backend; pubsub/invoke geçer → REQ-FUNC-03

## Faz 2b — Fast DDS backend  [0/2]
- <a id="b-030"></a>- [ ] **B-030** fastdds+fastcdr+foonathan_memory vendor + derleme → REQ-VEND-01
- <a id="b-031"></a>- [ ] **B-031** FastDDS backend (C wrapper); pubsub/invoke geçer → REQ-FUNC-04

## Faz 2c — Policy + Raporlama  [1/3]
- <a id="b-041"></a>- [x] **B-041** Policy engine (eşik+tip kuralı+override+fallback), `mo_dds_router.json` → REQ-FUNC-05 · *kanıt: `include/momaldds/mo_policy.h` + `maldds/mo_policy.c` (saf, allocation'sız) + `maldds/mo_policy_config.c` (cJSON adapter) + `config/mo_dds_router.json` + `tools/mo_router_probe`. `ctest` → 38 test case / 317 assertion PASS; politika testleri (13 case / 106 assertion) sıra, eşik sınırı (8192 dahil), joker kural, QoS-3 reddi, sağlık/fallback ve "hiçbiri yoksa uydurma" davranışını kilitler. Probe ile gerçek dosya üzerinden 6 senaryo doğrulandı (small→cyclone, 49152→fastdds, kural→fastdds+reason, qos3→fastdds, unhealthy cyclone→fallback fell_back=1, override→zmq) + reddi yolu rc=3. Doküman: [docs/MO_ROUTER.md](docs/MO_ROUTER.md), SIEM kaydı `mo.routing.decide`. 2026-11-22*
- <a id="b-042"></a>- [ ] **B-042** JSONL karar logu + backend stats JSON şeması → REQ-REP-01 · *kapsam notu: `mo_log` şeması ve sink'leri hazır (B-070) — buraya sadece `mo.routing.*` event'leri ve **gerçek sayaç kaynağı** eklenecek. Mevcut `tx/rx/errors` vtable sarmalayıcısının görüşü ve ZMQ'da hep 0 (mesajlar `mal_ctx` üzerinden akıyor); alarm kurmak için uygun değil, bkz. [docs/MO_LOG.md](docs/MO_LOG.md) §7.*
- <a id="b-043"></a>- [ ] **B-043** Boyut bazlı benchmark; eşik kalibrasyon raporu → REQ-FUNC-06

## Faz 3 — API + Deploy  [0/5]
- <a id="b-051"></a>- [ ] **B-051** Facade C API (libmomaldds) → REQ-API-01
- <a id="b-052"></a>- [ ] **B-052** REST JSON sunucu + NiFi demo flow → REQ-API-02
- <a id="b-061"></a>- [ ] **B-061** `deploy/<platform>/` paketleme scriptleri + moMalDDSConfig.cmake → REQ-DEPLOY-01
- <a id="b-062"></a>- [ ] **B-062** Kapalı-ağ build doğrulaması (clean checkout, offline) → REQ-DEPLOY-02
- <a id="b-063"></a>- [ ] **B-063** THIRD_PARTY_NOTICES.md + deploy paketine entegrasyon → REQ-LIC-01
