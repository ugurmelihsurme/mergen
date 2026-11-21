# CHANGELOG

## 2026-11-21 — B-012/B-013: backend vtable + ZMQ pubsub demosu uç uca çalıştı
- **B-012:** `include/momaldds/backend_ops.h` taşıyıcı vtable'ı (create/start/stop/destroy/
  mal_ctx/stats), `maldds/backend_registry.c` kaydı ve `maldds/backend_zmq.c` ZMQ sarmalayıcısı
  (`libmo_dds.a`). Backend istatistikleri (tx/rx/errors/fallback) core sarmalayıcısında — B-042
  raporlamasının tek kaynağı olacak.
- **Kritik bulgu — malzmq URI eşlemesi:** varsayılan mapping tüm trafiği `tcp://<uri-host>:<uri-port>`
  adresine gönderdiğinden aynı taban portu paylaşan süreçler trafiği kendine geri döndürüyordu.
  Çözüm: `mo_backend_create_ex(..., service_map)` + ZMQ backend'de `malzmq_mapping_uri_t` köprüsü —
  uzak PTP portu `"<uri><port>"` girişli haritadan, süreç bind portu `MO_ZMQ_BIND_PORT`'tan.
  (Kalıcı çözüm Faz 2c `mo_dds_router.json` policy dosyasına taşınacak.)
- **B-013:** `demo/mo_pubsub_demo` — broker/publisher/subscriber ayrı süreçler; `--role`,
  `--backend`, `--map` CLI'ları ile transport ve ağ seçimi config ile. **Uç uca doğrulama:**
  REGISTER→REGISTER_ACK, PUBLISH_REGISTER (transport iç ACK), PUBLISH→NOTIFY zinciri kuruldu;
  subscriber `testupdate` gövdesini çözdü (`firstsubkey=MY FirstSubkey`).
- **Restore edilenler:** CNES `malactor` kütüphanesi (CMakeLists + `malactor_library.h` +
  `mal_actor_t` opaque typedef; czmq 3.x zactor kullanır), `testarea_library.h`, testarea/com
  snapshot'ındaki kayıp composite/list typedef ve prototipleri, pubsub_app başlık typedef'leri.
- Build matrix: zmq'li ve zmq'siz ağaçlar + her ikisinde ctest %100. İlerleme **43%**.
  Sıradaki: B-014 (invoke demosu).

## 2026-11-21 — Faz 1 başlangıcı: ZMQ transport vendor + malzmq derlendi (B-010/B-011)
- **Vendor:** libzmq 4.3.5 (sha256 doğrulandı) + **czmq 3.0.2** `third_party/` altına alındı.
  Kritik bulgu: CNES malzmq/maltcp czmq **3.x** API'si kullanıyor (zctx/zsocket/zloop) — czmq 4.x
  bu API'yi sildi; 3.0.8 release asset'leri GitHub'dan kaldırıldığı için v3.0.2 tag archive kullanıldı
  (ayrıntı: [third_party/czmq/UPSTREAM.md](third_party/czmq/UPSTREAM.md)).
- **Vendor dosyası düzenlenmeden entegrasyon** ([VENDOR.md](VENDOR.md) kural 5): ClangFormat no-op
  modül shim'i (libzmq+czmq hedef çakışması), czmq FindZeroMQ için ZEROMQ_* cache short-circuit,
  CTestCustom.cmake (czmq_selftest yok sayılır), CMAKE_POLICY_VERSION_MINIMUM 3.5.
- **malzmq (B-011):** CMakeLists + version.h.in yazıldı; eksik `malzmq_library.h` (mal+malbinary+zmq+czmq
  include'ları, `byte` typedef) ve `malzmq.h` opaque typedef'leri restore edildi; transport linkleri
  `$<BUILD_INTERFACE>` ile export-set dışı tutuldu (paketleme B-061'de). `libmalzmq.a` üretildi.
- Build matrix: `-DMO_TRANSPORT_ZMQ=ON` ağacı + default (zmq'siz) ağaç; ctest her ikisinde %100.
- İlerleme: **33%**. [BACKLOG.md](BACKLOG.md). Sıradaki: B-012 (backend vtable), B-013 (pubsub demosu).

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
