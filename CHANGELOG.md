# CHANGELOG

## 2026-12-08 — B-042 ✅: JSONL karar logu + backend stats penceresi gerçek gönderim yolunda canlı (REQ-REP-01)
- **Kanıt (canlı, çok süreçli):** `scripts/check_routing.sh build-zmq` rc=0 — üç rollü pubsub
  (broker+publisher+subscriber, OS-seçimli portlar + `--map`) `MO_ROUTER_WINDOW_SEC=1` + JSONL
  ile koşuldu; **10 decide + 6 stats** kaydı, çift anahtar yok; katı denetim: decide tam alan
  kümesi (backend, policy_backend, decision, reason, fell_back, size_bytes, interaction,
  msg_id, latency_us, status), `Σ(stats.tx) == decide sayısı` (tx=10, rx=8), tx>0/rx>0.
  invoke demosu elle doğrulandı (decide=3, INVOKE, tx/rx tutarlı).
- **Bağlama:** `demo/src/app_router.c` — süreç singleton'ı + note_tx/note_rx yardımcıları;
  not'lar port edilmiş CNES app dosyalarında GERÇEK gönderim/alım çağrılarının etrafında
  (latency = çağrı çevresinde ölçülen CLOCK_MONOTONIC µs, rc<0 dahil). **Vendor ağaçlarına
  dokunulmadı (0 satır)** — vtable'ın ZMQ'da hep 0 olan tx/rx'i yerine gerçek sayaçlar
  `mo_backend_t.stats`'a aynalanıyor (bkz. docs/MO_LOG.md §7).
- **Kapanış koreografisi (B-023 tek çıkış kuralına uyum):** `mo_app_router_stop()` son kısmi
  pencereyi log sink'leri kapanmadan flush eder; `mo_app_router_shutdown()` actor thread'leri
  join edildikten sonra kilidi bırakır (`g_started` bayrağı bırakılmış-mutex kilidi UB'sini
  önler — not'lar no-op'a döner).
- **Birim + matris:** `tests/test_router.cpp` 9 case / 109 assertion; takım 55 case / 654
  assertion; `ctest` 5/5 (plain+zmq+cyclone matrisi); `check_logging.sh` rc=0 (regresyon yok);
  `scripts/verify.sh` YEŞİL.
- **Doküman:** docs/MO_ROUTER.md §5 (çalışma-zamanı bağlantısı + kanıt) / §6 (dürüst sınırlar:
  `reason` boyut dalında boş, tek slot ayrışması, SIGKILL'de son pencere flush edilmez);
  MO_LOG.md olay tablosuna `mo.routing.stats` + gerçek sayaç kaynağı; ARCHITECTURE.md
  "Bilinen sınır" kararı-≠-kayıt maddesi teslim edildi olarak güncellendi.
- **Sıra kararı:** işaretçi B-051'e taşındı — B-043/B-030/B-031 vendor zinciri ağ indirme
  onayı bekliyor (AGENTS.md "sormadan yapılmaz"; kullanıcıya soruldu, cevap gelmedi);
  B-051 onaysız başlayabilen tek madde ve Faz 3 zincirini (B-052/061/062/063) açıyor.

## 2026-12-06 — B-023 ✅: pubsub+invoke demoları Cyclone DDS üzerinden — Faz 2a kapandı (REQ-FUNC-03)
- **Kanıt (canlı, çok süreçli):** pubsub senaryosu `MO_DDS_DOMAIN=42 --backend cyclone`
  (3 süreç, `--map` YOK — DDS kendi discovery'sini yapıyor): subscriber REGISTER→ACK→
  **NOTIFY**→testupdate çözümü (`src_uri`, `firstsubkey = MY FirstSubkey`,
  `content_0 = hello world !!!!`)→"Subscriber done."→DEREGISTER→exit 0; publisher tam
  zincir (PUBLISH_REGISTER→ACK→PUBLISH MSG→DEREGISTER→ACK) exit 0; broker dört
  etkileşimi işledi (register/publish_register/publish/deregister). invoke: consumer
  `testinvoke_ack: 2, 0`→`testinvoke_response: 3, 0`→"Consumer done." exit 0; provider
  "Provider done." + SIGTERM ile temiz çıkış. **zmq regresyonu:** aynı senaryo zmq
  ağacında özdeş çıktıyla yeniden koşuldu (ARCHITECTURE §Demo komutları).
- **Kök-neden (ölçüldü):** CNES uygulamaları ilk mesajı `initialize()` içinde, DDS
  discovery eşleşmeden ÖNCE yazıyor — varsayılan best-effort/volatile QoS'ta örnek
  sessizce düşüp senaryo ilk hop'ta tıkanıyordu. **Çözüm (`backend_cyclone.c`):**
  RELIABLE + TRANSIENT_LOCAL + KEEP_ALL — writer, eşleşen reader ack'leyene kadar
  örneği saklıyor; teslim, discovery zamanlamasına bağlı değil. KEEP_ALL sınırsız —
  demo ölçeğinde sorun değil (derinlik sınırı gerekirse B-043 benchmark'ında ölçülür).
- **Actor katmanı (`demo/pthread_actor/`):** cyclone ağacında czmq/malactor yok —
  `mal_actor_*` API'sine birebir uyumlu pthread shim'i (terminate = bayrak, poll
  timeout = 100 ms, `zclock_sleep` makrosu shim header'da). Demo kaynakları
  (pubsub_app_*, invoke_app_*, app_shutdown) **değişmeden** derleniyor; shim yalnız
  `MO_TRANSPORT_ZMQ` OFF iken include path'e giriyor. VENDOR.md kural 4'e uygun:
  actor bağımlılığı cyclone ağacına yayılmıyor.
- **Demo main'leri:** `mo_backend_start` semantikleri farklı (zmq zloop'ta bloklar,
  cyclone anında döner) — birleşik çıkış kuralı eklendi: `g_stop` bayrağı (signal /
  `*_stop_transport`) VEYA tüm actor'ler ölmüş. Varsayılan backend zmq→cyclone
  fallback; usage `MO_DDS_DOMAIN` + "cyclone'da --map gerekmez" belgeliyor.
- **CMake:** demo kapısı `MO_TRANSPORT_ZMQ OR MO_TRANSPORT_DDS_CYCLONE`; `testarea`
  (transport-bağımsız generated tipler) ZMQ kapısından çıkarıldı; cyclone ağacı
  malactor yerine `mo_demo_actor_pthread` shim'ini linkliyor.
- **Not (CNES semantiği):** actor sırası önemli — subscriber, publisher PUBLISH'lamadan
  ÖNCE REGISTER olmalı; broker yalnız kayıtlı subscriber'ları NOTIFY eder (ilk koşuda
  publisher 1 s önce publish edince NOTIFY hiç gitmedi — ölçülüp belgelendi).
- **Kanıt kapısı:** ctest plain/zmq/cyclone **5/5** (cyclone 49 case / 599 assertion —
  QoS değişimi B-021/B-022 guard'larını bozmadı); `scripts/verify.sh` YEŞİL rc=0.
  İşaretçi B-042'ye taşındı (Faz 2c: gerçek tx/rx sayacı + JSONL karar logu).

## 2026-12-06 — B-022 ✅: chunk katmanı — MODC dış çerçeveleme + guard'lar + backend e2e
- **Yeniden plan (bkz. PLAN "Engeller" 2026-12-06):** `malsplitbinary` chunk mekanizması
  değil, bitfield'lı bir MAL kodlama biçimi — chunk'lama kendi katmanımızda **dış
  çerçeveleme** olarak tasarlandı; v1 (MODS) zarfı bayt-bayt korundu, decode magic'e
  göre dallanır (MODS → v1 yolu, MODC → birleştir + v1 çöz). Tek giriş noktası değişmedi.
- **Çerçeve (`maldds/mo_dds_core.[ch]`):** `"MODC"` + sürüm(1) + `v1_len` + `chunk_size`
  + `chunk_count` (BE u32) + v1 zarf baytları; uzunluk tam `17 + v1_len`, chunk'lar v1'in
  bitişik dilimleri. Encode eşiği aşan zarfı sarar (`MO_DDS_CHUNK_THRESHOLD` 8192 — adlı
  sabit, B-042'de router config'ine taşınacak); decode her alanı doğrular: sıfır alan,
  kapsama yetersizliği, minimal olmayan count (boş son chunk), uzunluk uyuşmazlığı,
  bozuk sürüm/magic → hepsi reddediliyor. 64-bit geometri hesabı (taşma simetrisi).
- **Testler (TDD — önce kırmızı, sonra yeşil):** `tests/test_dds_core.cpp` 8 case /
  228 assertion `[dds-core]`: büyük payload roundtrip (3×eşik+101 B), iç dilimin doğrudan
  v1 çözümüyle birebirliği, 8 bozuk-çerçeve guard'ı, eşik seçimi (küçük → MODS,
  eşik+1 → MODC). `tests/test_backend_cyclone.cpp` 3 case / 54 assertion `[cyclone]`:
  eşik+1000 B gövde **gerçek Cyclone participant** üzerinden publish→receive
  bit-identical — backend codec'i çağırıyor, çerçeveyi bilmiyor (transparent).
- **Kanıt:** tam takım plain **46 case / 545 assertion**, cyclone **49 case / 599
  assertion**; `ctest` 5/5 (build + build-cyclone); `scripts/verify.sh` YEŞİL rc=0.
  İşaretçi B-023'e taşındı (Faz 2a kapanışı: demolar `--backend cyclone` ile).
- **Kayıt düzeltmesi:** header'daki "authentication_id … (v2, see B-022)" yorumu
  tutarsızdı (B-022 authentication taşımıyor) — "a v2 concern; no backlog item yet"
  olarak düzeltildi (yeniden plan adım 4'te promise edilmişti).
- **Süreç notu:** `mo_dds_core.c` her konfigürasyonda derlenir (birim-test politikası);
  cyclone kapısı yalnız backend + `gen/mo_payload.[ch]` ekler (1e6d8c9'da düzeltilmişti).

## 2026-12-05 — B-021 ✅: Cyclone backend smoke — vendored `libddsc` ilk kez gerçek veri taşıdı
- **`maldds/backend_cyclone.c`** (vtable: create/start/stop/destroy/mal_ctx) + registry
  kaydı `MO_HAVE_CYCLONE` kapısında (cyclone'siz ağaçta derlenmiyor — CMake koşulu).
  Topic: opaque `octet sequence`; descriptor bir seferlik idlc artifact'i
  (`idl/mo_payload.idl` → `maldds/gen/mo_payload.[ch]`; build codegen çalıştırmaz —
  PLAN Kararlar #6, `maldds/gen/README.md`).
- **Codec v1 zarfı** `maldds/mo_dds_core.[ch]`: "MODS" + sürüm baytı + malbinary
  başlık+gövde; yok-sayılan string'ler boş kodlanır (malbinary encoder NULL'da
  `strlen`'e düşüyor). Backend publish→receive yolu bu zarf üzerinden uçtan uca
  doğrulandı → B-022'nin codec kısmı fiilen indi (kalan: chunk'lama + `test_dds_core.cpp`).
- **Kök-neden — Cyclone 0.10.5 loan semantiği:** NULL tamponla `dds_take` sample'ı
  **reader-loan**'dır (reader'da önbelleklenir, `rd->m_loan`); `dds_sample_free` ile
  free etmek `dds_reader_delete`'te double-free yapıyordu (`free(): invalid pointer`;
  GDB: `dds_reader_delete → sertype_default_free_samples → malloc_printerr`).
  Düzeltme: `dds_return_loan`. **Kural:** NULL tampon `dds_take` sample'ı asla
  kendimiz free edilmez — loan geri verilir.
- **Gerçek temizlik geri kondu:** `dds_delete(participant)` + `dds_delete_qos`;
  reader endpoint destroy'da siliniyor. Topic **kasıtlı silinmez** —
  `dds_create_topic` ad+participant aramasıdır; topic+type+writer participant ile
  geri kazanılır.
- **Kanıt:** `test_backend_cyclone` 2 case / 30 assertion `[cyclone]` PASS; tam
  takım 40 case / 347 assertion; `ctest` (build-cyclone) 5/5; `scripts/verify.sh`
  YEŞİL rc=0 (plain/zmq/cyclone matrisi + canlı log). İşaretçi B-022'ye taşındı.
- **CNES header düzeltmesi (PLAN Kararlar #5 — minimal, burada notlu):**
  `mal_endpoint.h` / `mal_poller.h`'daki `extern "C" {%` yazım hatası giderildi;
  C++ tüketicisi için header'lar derlenemez durumdaydı.

## 2026-12-05 — fix(process): stall saati off-by-one — tamamlama ebeveyne yazılıyordu
- **Hata:** `stall_check.sh` BACKLOG geçmişini yeni→eski yürürken iki commit arasındaki
  `[x]` farkını **eski** commit'in sha/ts'sine yazıyordu; oysa farkı **yeni** commit
  üretir. Sonuç: B-021'in kendi tamamlama commit'i (4e709ad) 5 gün önceki replan
  commit'ine (7660cf4) yazıldı → yanlış TIKANMA (rc=2) + hayalet "çaba var, çıktı yok".
  Geçmiş raporlarda da aynı hata vardı: madde ID'leri doğruydu (fark kümesi), zaman
  damgası her zaman bir commit eskidi.
- **Düzeltme:** `added` artık yeni commit'e (`prev_meta`) yazılıyor. `removed`
  (geri-alma) yolu değişmedi — orada eski commit maddenin tamamlandığı yer ve rapor
  metni ("…commit'inde tamamlanmış madde tekrar açık") buna göre.
- **Kanıt:** düzeltme sonrası `stall_check.sh` → "Son tamamlama: B-021 … commit
  4e709ad, 0s 9dk önce", TIKANMA: YOK rc=0. Geçici klon + `git revert 4e709ad`
  → [geri-alma] B-021 yakalandı, atıf yine 4e709ad. Keşfi: B-021 kapanışı sırasında
  `resume.sh` tamamlama commit'inden hemen sonra 5 günlük "tıkanma" gösterdi.

## 2026-11-30 — 1 saat kuralının 2. tetiklenmesi: B-021 üç maddede bölündü
- **Kök neden:** eski B-021 (core eşleme + Cyclone backend + 2 demo, boyut L) 1 saat
  kuralına sığmıyordu; demolar yalnız `--backend zmq` kabullendiği için maddenin
  tamamı bitmeden görülebilir ilerleme üretemezdi. Son tamamlama (B-016) ile 8 gün
  (699051 sn) geçmiş, arada yalnız 2 süreç commit'i vardı.
- **Karar:** B-021 → **B-021** smoke (vtable + opaque topic + 1 ham payload, S) →
  **B-022** `maldds_core` eşleme + birim testleri (transport'tan bağımsız, M) →
  **B-023** demolar `--backend cyclone` (M). REQ-FUNC-03 tamamlanma maddesi
  B-023'e bağlandı; PLAN "Engeller" 2. satırı yazıldı; NEREDEYİZ sırası yeniden
  numaralandı (12 açık madde). İlerleme 15/29 (52%).

## 2026-11-22 — 1 saat kuralı: git'ten türetilen ilerleme saati + yeniden planlama prosedürü
- **`scripts/stall_check.sh`**: kullanıcı kuralını uygular — 1 saat içinde `[x]`
  yoksa rc=2 (plana dön). Saat **git'ten türetilir**: BACKLOG.md geçmişinde `[x]`
  sayısını artıran son commit = son tamamlama (madde + zaman). Durum dosyası yok →
  çürüyemez; git'te olmayan tamamlama tamamlanmamıştır. Rapor engelleri *sıradaki
  işe* göre yargılar (sırayı bekleyen bağımlılıklar bilgi olarak ayrılır),
  guard kırmızısını ve **geri-alma**yı (tamamlanmış maddenin tekrar açılması) yakalar.
  ctest'e **girmeden bilinçli**: geçen süre bir build hatası değildir.
  `--note` ile deneme izi `.mo/attempts.log`'a (gitignored; kanıt git'tedir).
- **`scripts/watchdog.sh`** (+ `scripts/systemd/` user birimleri): saat kimse
  bakmasa da işler; tıkanmada `.mo/stall_alerts.log` + yeniden planlama komutu.
  Planı **değiştirmeyi reddeder** — karar, script'in işi değil.
- **`resume.sh`** artık ilerleme saatini her oturumun başında gösterir;
  **`check_tracking.sh`** AGENTS §"Yeniden planlama" ve PLAN §"Engeller" bölümlerinin
  varlığını mekanizmanın parçası olarak denetler (mutasyon: bölümleri sil → FAIL).
- **Kuralın ilk tetiklenmesi, ilk dersini üretti:** saate göre 2s51d'dır `[x]` yoktu,
  çünkü son commit'ler (mekanizma + test_hygiene) **planlanmamış iş**ti. Prosedür
  uygulandı: kök neden PLAN.md "Engeller"e yazıldı, iş B-016 olarak kanıtıyla kapatıldı
  (geriye dönük — madde işten sonra yazıldı; bu, saatin çalıştığının kanıtı),
  ve yeni kural: **commit'siz `[x]` = planlama kusuru**. İlerleme 15/27 → %56.
- **Doğrulama:** `stall_check.sh` limit=1 → rc=2 (süre engeli + B-004 ⛔), limit büyük
  → rc=0; regresyon geçici klonla yakalandı; git'siz dizin rc=1; `advance_next` 4 yol
  rc=1/1/2/0; guard'ların kırmızısı rapora sızıyor; `check_tracking.sh` önce KIRMIZI
  (bölümler yok) → eklenince YEŞİL (TDD).


## 2026-11-22 — Sormadan ilerleme mekanizması (AGENTS.md + resume/advance_next/verify) ve ölçülen bir test hatası
- **Mekanizma:** `AGENTS.md` (onay beklemeden çalışma protokolü, sınırlarıyla) + üç script:
  `scripts/resume.sh` (tek giriş noktası: git durumu, **SIRADAKİ İŞ** + kabul kriteri + bağımlılık,
  build ağaçlarının tazeliği, sonraki komut), `scripts/verify.sh` (kanıt kapısı; `--quick` mevcut
  ağaçlarda guard+ctest, tam modda temiz `plain/zmq/cyclone` matrisi + canlı SIEM kontrolü),
  `scripts/advance_next.sh` (işaretçiyi BACKLOG+PLAN'da **birlikte** taşır; tamamlanmış/olmayan
  maddeye taşımayı reddeder, guard kırmızıysa rollback). `check_tracking.sh` üçünü de denetler:
  BACKLOG↔PLAN işaretçi uyumu ve mekanizma dosyalarının varlığı artık test konusu.
- **Ölçülen hata (guard'ın ilk işi):** `build-shared`'ı yeniden configure edince `mo_unit_tests`
  kırmızı oldu — `mo_log_severity_name(x) == "DEBUG"` **adres** kıyaslıyordu; statik build'de iki
  literal aynı adrese birleştiği için 6 kontrol yanlışlıkla geçiyordu, shared build'de düşüyordu.
  Test `std::string(...)` ile içerik kıyaslayacak şekilde düzeltildi. Kodu değiştirmeden geçen/çöken
  bir test, hatayı gizleyen bir testtir.
- **Yeni guard:** `scripts/check_test_hygiene.sh` (ctest `test_hygiene`) — `const char *` dönen
  API'leri **başlıklardan** okur (yeni API otomatik kapsanır), testlerde literal'e `==`/`!=` ile
  kıyaslanan çağrıları kırmızı yapar. Mutasyonla doğrulandı (hatalı satır geri kondu → rc=1).
- **Kayıt dürüstlüğü:** B-003'ün "statik+shared testler PASS" kanıtı o gün yalnız `malbinary_roundtrip`
  içindi (tests/ o ağaçlara kayıtlı değildi) — not eklendi, iki ağaç yeniden configure edilip
  **5/5 ctest PASS** olarak yeniden kanıtlandı. Dört build ağacı da tazelendi (bayat ağaç artık
  `resume.sh`/`verify.sh` çıktısında **BAYAT** olarak görünür, "OK" diye sayılmaz).
- **Doğrulama:** `verify.sh --quick` → 4 ağaç × 5 test PASS, yeşil; `advance_next.sh` dört yol
  (tamamlanmış/olmayan/biçim hatası/no-op) beklendiği gibi rc=1/1/2/0.


## 2026-11-22 — B-020: Eclipse Cyclone DDS 0.10.5 vendor + in-tree derleme (Faz 2a'ya giriş)
- **Vendor:** cyclonedds `0.10.5` tag archive (release asset yok) → `third_party/cyclonedds/`,
  15 MB / 1033 dosya, sha256 `ec3ec898…821848`, `UPSTREAM.md` (orijin, budama listesi,
  derleme bayrakları, **uygulanan yama: yok**). 11.x bilinçli seçilmedi: kapalı ağ hedefinde
  davranış sürprizi istemiyoruz; 0.10 hattının son sürümü.
- **Budama (5.5 MB):** `docs/dev|manual` (yalnız `BUILD_DOCS`+Sphinx), `examples`, `fuzz`,
  `.azure`, `WiX`, CI dosyaları. `docs/CMakeLists.txt` **korundu** — kök CMake onu koşulsuz
  ekliyor; budamadan önce her yolun CMake referansı doğrulandı, `.gitmodules` boş (alt modül yok).
- **Entegrasyon, vendor'a dokunmadan:** kök `CMakeLists.txt`'te `MO_TRANSPORT_DDS_CYCLONE`
  (varsayılan **OFF** → mevcut zmq'li/zmq'siz matris aynen kalır). Bayraklar **dizin-kapsamlı
  normal değişken**: vendorun `cmake_minimum_required(3.16)`'sı CMP0077'yi NEW yaptığı için
  `option()` bunları görür ve **CACHE zehirlenmez** (bizim `BUILD_TESTING`/ctest davranışımız
  bozulmaz). `CMAKE_SKIP_INSTALL_RULES=ON`: Cyclone'un `install()` kuralları deploy prefix'ine
  sızmaz (paketleme kararı B-061'de bizde).
- **Kritik karar:** **idlc/Java codegen kullanılmayacak.** DDS Topic'i elle tanımlı opak
  `octet sequence`; MAL başlık+gövde zaten malbinary ile serileşiyor — ikinci bir serileştirme
  katmanı ve ek toolchain gereksiz. Bu, air-gap kuralını korumak için bağlayıcı (B-021).
- **Doğrulama:** izole ham ağaç (GCC 16, CMake 4.x) configure+build rc=0, **0 hata** (2 uyarı),
  ~60 sn; proje içinde `cmake --preset linux-x64-cyclone` → `lib/libddsc.a` 2.2 MB,
  `nm` → `T dds_create_participant`; `ctest` **3/3** ve `ctest -N` yalnız bizim 3 testimiz
  (vendor testleri dahil olmadı); `cmake --install` → prefix'te dds dosyası **yok**;
  varsayılan + zmq ağaçlarında `cyclonedds` referansı yok (reconfigure rc=0).
- Yeni preset `linux-x64-cyclone` (configure+build). VENDOR.md satırı gerçeğe çekildi.
  İlerleme **14/26 (%54)**. **Sıradaki iş: B-021** — Cyclone backend (policy'nin `cyclone`
  adı artık boş vaat değil, kütüphane hazır; backend yok).
- **Vendoring sırasında bulunan iki gerçek air-gap hatası** (ayrı commit `699581b`): kök
  `.gitignore`'daki `core` kalıbı `third_party/cyclonedds/src/core/`'u (427/1034 dosya),
  czmq'nin kendi `.gitignore`'undaki `czmq_selftest*` kalıbı CMake'in koşulsuz istediği
  `src/czmq_selftest.c`'yi yutuyordu — ikisi de **taze clone'da** build'i kırardı, buradaki
  ağaçta görünmüyordu (dosyalar diskte). Artık `scripts/check_vendor_complete.sh`
  (ctest `vendor_complete`) disk↔git eşitsizliğini kırmızı yapar; VENDOR.md kural 8.

## 2026-11-22 — kayıt gözden geçirmesi: ilerleme artık makineyle doğrulanıyor, sonraki iş ilan edildi
- **`scripts/check_tracking.sh` (yeni, ctest'te `tracking`):** ilerleme sayısını maddelerden
  yeniden sayar (anchor'dan bağımsız regex), faz başlıklarıyla ve REQUIREMENTS durumuyla
  karşılaştırır; `[x]` → `kanıt:` ve açık madde → `sonraki:` zorunlu; `SIRADAKİ İŞ` açık bir
  maddeyi işaret etmeli. **Kırmızı→yeşil yazıldı:** ilk koşu 4 gerçek tutarsızlık yakaladı
  (`Faz 0 [4/6]`→5/6, `Faz 1 [0/5]`→5/5, REQ-FUNC-05 `⏳` ama B-041 ✅, 12 açık maddenin
  `sonraki:` alanı yok). Bundan sonra kayıt çürümesi `ctest`'i kırar — elle tutulan sayı yok.
- **Bulgular ve düzeltmeler:** (a) sayımlar `grep '^- [ ]'` ile denetlenemiyordu (kalemler
  anchor öneki taşıyor) → script anchor-bağımsız saysın; (b) DEPLOY.md **olmayan**
  `scripts/package.sh/ps1` komutlarını öneriyordu → "⏳ B-061" işaretlendi, yerine bugün
  çalışan `cmake --install --prefix` yazıldı; (c) `file_encoding.c` yetim TODO'su artık
  **[B-006](BACKLOG.md#b-006)** kalemi; (d) yapılmış ama izlenmeyen birim test altyapısı
  **[B-015](BACKLOG.md#b-015)/[REQ-TEST-01](REQUIREMENTS.md)** olarak kanıtıyla kapatıldı.
- **Görünürlük:** BACKLOG'a **📍 NEREDEYİZ** panosu (sonraki iş + gerekçe + ilk adım +
  doğrulanmış taban + 13 açık işin sıra/bağımlılık/boyut/risk tablosu); her açık maddede
  `sonraki:` ve bağımlılık; PLAN.md faz tablosuna **Durum** sütunu ve `Sonraki iş` satırı.
- **Bağımlılık gerçeği:** B-043 (eşik kalibrasyonu) **B-020 + B-030'a** bağlı — tek transport
  derlemedeyken ölçüm anlamsız; B-051 bilinçli olarak B-042'nin ardında (arayüzü raporu
  belli olmadan dondurmak sonradan kırma maliyeti).
- İlerleme **13/26 (%50)** — payda iki kalem büyüdü (B-006 açık, B-015 kapalı→açık kayıt).
  **Sıradaki iş: B-020** — cyclonedds vendor (kabul kriteri BACKLOG'da).

## 2026-11-22 — B-041: yönlendirme policy engine + `mo_dds_router.json` + probe aracı
- **Karar motoru (REQ-FUNC-05):** `mo_policy_decide()` — saf, allocation'sız C; sinyal sırası
  **override → tip kuralı → boyut eşiği (8192, dahil) → QoS-3 kabiliyeti → sağlık/fallback**.
  Kullanılabilirlik tek yüklede: `enabled=0` hiçbir adımda seçilmez; sağlık yalnız fallback açıkken
  yönlendirmeyi değiştirir; raporsuz backend sağlıklı sayılır. Hiçbir backend yoksa **uydurma yok**:
  `unavailable` + `-1`. QoS-3'ü taşıyacak backend yoksa mesaj **reddedilir** (sessiz düşürme yok).
- **Config:** `config/mo_dds_router.json` + `mo_policy_config_load_json/file()` (cJSON 1.7.18 vendor).
  Sıkılık asimetrik: bilinmeyen anahtar yok sayılır (ileri uyumluluk), **tipi yanlış bilinen anahtar
  reddedilir ve anahtarı söyler**; `backends` bölümü varsayılan tabloyu değiştirir; kural tanımsız
  backend'e işaret edemez (yazım hatası = yükleme hatası, "rastgele yönlendirme" değil); tablolar
  kırpılmaz (8 backend / 16 kural üstü redd); başarısız yükleme varsayılanlara döner.
- **Araç:** `tools/mo_router_probe` — gerçek dosyadan karar sorar, `mo.routing.decide` SIEM kaydını
  üretir; çıkış kodları `0/2/3` (yönlendirildi/config hatası/reddedildi). Transport'tan bağımsız —
  her transport kapalıyken bile inşaa edilir.
- **Testler:** 13 yeni case / 106 assertion (toplam 38 case / 317). Kırmızı→yeşil TDD ile yazıldı;
  ilk kırmızı koşu gerçek bir tasarım hatası yakaladı: loader `backends` bölümünü varsayılan
  tabloya **ekliyordu** — dosya "neyin var olduğu"nun tek yetkilisi olmalı; iki testin düşmesi
  aynı kökten geliyordu (yalnız cyclone yazan dosya fastdds/zmq'yi sessizce açık bırakırdı).
- Dokümanlar: **docs/MO_ROUTER.md** (yeni: sinyaller, config şeması, sıkılık kuralları, gerçek
  çıktılar, dürüst sınırlar), ARCHITECTURE §Policy güncellendi, MO_LOG event kataloğuna
  `mo.routing.decide`/`mo.routing.probe` eklendi, VENDOR.md'ye cJSON satırı.
- İlerleme **50%** (12/24). Sıradaki: B-042 (karar kaydını gerçek gönderim yoluna bağlamak) veya B-020 (Cyclone vendor).


## 2026-11-22 — B-070: yapısal loglama + SIEM hattı; C++17 tabanı; B-014 kapatıldı
- **Loglama (B-070 / REQ-LOG-01):** üç katman — `include/momaldds/mo_log.h` (saf C API),
  `maldds/mo_log_fields.{h,c}` (**wire format**: ISO8601 UTC, syslog seviye adı, JSON kaçışı,
  RFC 5424 HEADR+SD), `maldds/mo_log_spdlog.cpp` (adapter: seviye, stdout/dönen dosya/UDP/TCP sink,
  kayıt başına flush). Adapter değişse de SIEM sorgusu bozulmaz — iddia `ctest` ile kilitli (DIP).
  Konfig env ile (`MO_LOG_LEVEL/FORMAT/FILE/SYSLOG/SYSLOG_PROTO/APP/HOST/FACILITY`); **açılışta log kapalı**,
  bozuk değer logu susturmaz. Vendor: **spdlog 1.14.1 header-only** (`third_party/spdlog`, MIT, fmt yok).
- **Rezerv anahtar koruması:** `ts/severity/event/app/host/pid/msg/facility` çağrıcı alanı olarak
  geçerse düşürülür → hiçbir kayıt çift anahtar üretemez (strict collector reddederdi). Taşınmaz.
- **Canlı doğrulama:** `scripts/check_logging.sh` — 3 rollü gerçek çalıştırmanın JSONL'i satır satır
  parse edilir (duplicate-key hook) + UDP collector `[mo@32473]` kayıtlarını gerçekten alır.
  2 ardışık koşu rc=0 (12 kayıt / 4 event, 4 syslog kaydı). Portlar OS'tan, prosesler PID ile → paralel koşabilir.
- **Düzeltilen gerçek hata:** `mo.transport.backend.start` kaydı `bind_port` olarak URI taban portunu
  yazıyordu; service-map'li kurulumda soket `MO_ZMQ_BIND_PORT`'a bağlanır → operatör **sahip olunmayan**
  bir portu dinliyor sanırdı. Artık `bind_port` = gerçek soket portu, `uri_port` ayrı alan.
- **Dürüst sınır:** `stats tx/rx/errors` vtable sarmalayıcısının görüşü; ZMQ'da mesaj `mal_ctx`'ten
  aktığı için hep 0 → bu alarma kurulmaz, gerçek sayaç B-042'de (BACKLOG'a not düşüldü).
- **C++ tabanı:** bizim kaynaklar **C++17** (`MO_CXX_STANDARD=14|17`, eski MSVC için 14 kapısı açık),
  vendor MAL ağacı kendi `11`'inde kalır (`LibraryConfig.cmake` vendor tabanı bilerek 11 bırakıldı).
- **B-014 kapatıldı:** invoke demosu taze doğrulandı (INVOKE→ACK→RESPONSE, "Consumer done."/"Provider done.").
  Bulgu: `--map` olmadan aynı taban portu trafiği kendine geri döndürür — çok süreçli kurulum harita taşımak zorunda.
- İlerleme **46%** (11/24). Sıradaki: B-020 (Cyclone vendor) veya B-041 (policy engine).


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
