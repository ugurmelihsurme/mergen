# PLAN — CCSDS MO over DDS (mo_dds_app)

> **Gereksinimler:** [REQUIREMENTS.md](REQUIREMENTS.md) · **Takip:** [BACKLOG.md](BACKLOG.md) · **Tasarım:** [ARCHITECTURE.md](ARCHITECTURE.md) · **Deploy:** [DEPLOY.md](DEPLOY.md) · **Vendor:** [VENDOR.md](VENDOR.md)

**Goal:** CCSDS Mission Operations (CNES libccsdsmo, vendor'lı) üzerine takılabilir transport backend'leri (ZMQ → Cyclone DDS → Fast DDS), boyut/tip bazlı otomatik yönlendirme + JSON raporlama ve bunu dışarıya açan facade/REST API; her şey kapalı ağda sadece derleyiciyle derlenebilir (tüm 3P kaynak vendor).

**Architecture:** CNES `mal_binding` arayüzünün üstüne `dds_backend_ops` vtable katmanı; `maldds_core` mesaj eşleme + policy engine + metrics taşır. Backend'ler derleme opsiyonlarıyla seçilir. Deploy paketi self-contained statik link varsayılanıdır.

**Tech Stack:** C11 (CNES çekirdeği), CMake ≥3.17, ZeroMQ 4.3.5 (MPL-2.0), Eclipse Cyclone DDS (EPL-2.0), eProsima Fast DDS+fastcdr+foonathan_memory (Apache-2.0), ileride cpp-httplib (MIT) facade.

## Global Constraints
- Build internet erişimi gerektirmez; 3P kaynaklar `third_party/` altında ([VENDOR.md](VENDOR.md)).
- Varsayılan: statik link (`BUILD_SHARED_LIBS=OFF`), Release.
- `maltcp` Windows build'inde kapalı (pthread); libsodium/TLS kapalı.
- GCC/Clang/MSVC uyumu; C standardı: C99+ (modüllerde gerekçeli istisna olabilir). C++ tabanı iki katmanlıdır: vendor CNES ağacı C++11, bizim kaynaklarımız `MO_CXX_STANDARD` (varsayılan **17**, eski MSVC için 14).
- Bir backlog maddesi kanıtsız DONE edilmez ([REQUIREMENTS.md](REQUIREMENTS.md) kabul kuralı); ilerleme sayıları `scripts/check_tracking.sh` ile maddelerden yeniden sayılır ve ctest'te `tracking` olarak koşar — kayıt çürümesi test kırar.

## Fazlar
| Faz | Çıktı | Doğrulama | Durum | Backlog |
|---|---|---|---|---|
| 0 | mal zinciri in-tree derlenir; encoding roundtrip; compat shim; opsiyon iskeleti | `testencoding` exit 0; MinGW smoke | 🔨 5/7 (B-004 ⛔, B-006 açık) | [B-000..006](BACKLOG.md#faz-0--temel-zincir--vendor-altyapısı) |
| 1 | libzmq vendor, malzmq, `backend_ops.h` vtable, pubsub+invoke demoları, birim test altyapısı, sormadan-ilerleme + tıkanma yoklaması | 2 süreçli canlı demo | ✅ 7/7 | [B-010..016](BACKLOG.md#faz-1--zmq--backend-vtable) |
| 2a | cyclonedds vendor, Cyclone backend smoke, maldds_core eşlemesi, demolar Cyclone'da | smoke ctest + aynı demo DDS üzerinden | ✅ 4/4 (B-020/B-021/B-022/B-023) | [B-020..023](BACKLOG.md#faz-2a--cyclone-backend) |
| 2b | fastdds vendor + C wrapper backend | aynı demo FastDDS üzerinden | ⏳ 0/2 | [B-030..031](BACKLOG.md#faz-2b--fast-dds-backend) |
| 2c | Policy engine + fallback + JSONL/JSON raporlama + benchmark | büyük/küçük mesaj otomatik yönlenir, JSONL kanıtı | 🔨 2/3 (B-041/B-042 ✅, B-043 açık) | [B-041..043](BACKLOG.md#faz-2c--policy--raporlama) |
| 3 | Facade C API, REST JSON (NiFi uyumlu), deploy paketleri | clean-checkout offline build + paket demosu | ⏳ 0/5 | [B-051..063](BACKLOG.md#faz-3--api--deploy) |

Ek: [Gözlemlenebilirlik](BACKLOG.md#gözlemlenebilirlik-talep-sağlam-loglama--siem) (B-070 loglama, B-015 kapsamında test altyapısı) ✅ tamamlandı.

**Sonraki iş: B-071** (Tüm dokümantasyon İngilizce + guard jeton göçü; REQ-DOC-02) — kullanıcı talimatı 2026-12-10; tıkanma kaydı aşağıdaki tabloda, gerekçe ve ilk adım [BACKLOG.md](BACKLOG.md) "📍 NEREDEYİZ" bölümünde.

## Engeller ve yeniden planlama
> 1 saat kuralı tetiklenince (`scripts/stall_check.sh` rc=2) buraya **bir satır** yazılır:
> tarih · süre · kök neden · karar. Prosedür: [AGENTS.md](AGENTS.md) §"Yeniden planlama".
> Boş bölüm = saatin hiç tetiklenmediği (veya tetiklendiyse kayıt eksik — `tracking` bunu kırmızı yapar).

| Tarih | Süre | Kök neden | Karar |
|---|---|---|---|
| 2026-11-22 | 2s51d (B-020'dan bu yana) | Son saatlerde 3 commit üretildi (sormadan-ilerleme mekanizması + test_hygiene guard) ama **hiçbir `[x]` yok** — iş planlanmamıştı, saat onu görmedi | İş madde olarak geriye dönük eklendi ve kanıtıyla kapatıldı ([B-016](BACKLOG.md#b-016)); kural "commit'siz `[x]` = planlama kusuru" AGENTS.md'ye alındı; **B-021'e dönüldü** (bağımlılığı B-020 ✅, guard'lar yeşil — başka engel yok) |
| 2026-11-30 | 8g (699051 sn, B-016'dan bu yana) | Eski B-021, 1 saat kuralına sığmayacak boyuttaydı: core eşleme + backend + 2 demo tek madde (L), üstüne demolar yalnız `--backend zmq` kabullediği için maddenin tamamı bitmeden görülebilir ilerleme üretemezdi; mekanizma kurulduktan sonra çalışma durdu | B-021 üç maddede bölündü: **B-021** smoke (vendored kütüphane gerçekten veri değiştiriyor mu — en büyük bilinmeyen, S) → **B-022** `maldds_core` eşleme + birim testleri (transport'tan bağımsız, M) → **B-023** demolar `--backend cyclone` ile (M); REQ-FUNC-03 artık tamamlanma maddesi B-023'e bağlandı |
| 2026-12-08 | 47s57dk (B-023'ten bu yana) | B-042 önceki oturumda başlatılmış ama yarım bırakılıp commit'siz durmuş: router çekirdeği (`mo_router.c`) + emit katmanı (`mo_router_emit.c`) + 9 birim guard yazılmış ve yeşil (55 case / 654 assertion; `verify --quick` YEŞİL), fakat gönderim yoluna bağlama (`note_tx/note_rx` çağırıcısı yok), canlı kanıt script'i ve kayıtlar yapılmamış — oturum madde ortasında bitmiş, B-023'ten beri 0 commit | Dış engel yok; sıra değişmiyor (işaretçi B-042'de kalır). Engel iki adımda kaldırılıyor: (1) doğrulanmış yeşil dilim aralıklı commit olarak commit'lenir (hook'lar henüz çağrılmadığından davranış değişimi yok), (2) `note_tx/note_rx` gerçek gönderim yoluna bağlanır + `scripts/check_routing.sh` canlı kanıtı (örnek: `check_logging.sh`) + doküman/kayıt — B-042 kanıtla kapatılır |
| 2026-12-06 | 15s16dk (B-021'den bu yana) | B-022'nin "malsplitbinary ile chunk'lama" ifadesi vendor API'sinde karşılıksız: `malsplitbinary` bitfield'lı bir MAL kodlama biçimidir (boolean'ları bite paketler), mesaj bölme mekanizması DEĞİLDİR; ayrıca `mo_dds_core.c` yalnız `MO_TRANSPORT_DDS_CYCLONE=ON` iken derlenip birim-test politikasıyla (her konfigürasyonda derlenir) çelişiyordu — madde başlanamıyordu | B-022 OpenCode analiziyle alt adımlara bölündü (0a CMake koşulluluğu → 1 guard testleri → 2 chunk katmanı → 3 backend e2e → 4 kayıtlar); chunk'lama kendi katmanımızda **dış çerçeveleme** (outer framing) olarak tasarlanacak, v1 zarf bayt-bayt korunacak; eşik sabiti `mo_dds_core.h`'da adlı sabit olarak tanımlanacak (B-042'de config'e taşınır); header'daki "v2, see B-022" yorum tutarsızlığı adım 4'te düzeltilecek |
| 2026-12-10 | 48s (B-042'den bu yana) | Oturum B-042 kapanışından (550d02b) sonra durdu; kullanıcı plan dışı yeni talimat verdi: **tüm dokümantasyon İngilizce kalmalı** (readme/architecture/vendor/changelog/…). Dış engel yok; kök neden: planlanmamış iş — saat tam da bunu gösterdi | İş backlog'a **B-071** olarak eklendi (REQ-DOC-02), işaretçi B-051→B-071 taşındı; B-051 sırası korunuyor (öncelik tablosunda 2. sıra). Kritik kısıt: guard script'leri Türkçe jetonları ayrıştırıyor (`SIRADAKİ İŞ`, `kanıt:`, `sonraki:`, …) — çeviri ile jeton göçü AYNI commit'te, yoksa `tracking` guard kırmızı olur |


## Kararlar (kilitli)
1. Cyclone-first sıralama (C API, saf C çekirdeğe uyum); FastDDS büyük mesaj için ikinci backend.
2. Policy default: ≤8KB→cyclone, >8KB→fastdds; tip/override kuralları config'de. ([ARCHITECTURE.md](ARCHITECTURE.md#policy-engine))
3. Raporlama JSONL akış + pencereli stats JSON; REST sonra aynı şemayı sunar.
4. Dağıtım: `deploy/<platform>/` self-contained; tüketici `find_package(moMalDDS)` veya drop-in.
5. CNES kodu mümkün olduğunca az değiştirilir; yapısal değişiklikler gerekçeli ve commit'te notlu.
6. DDS topic descriptor: build pipeline'ında codegen **çalıştırılmaz**; `maldds/gen/mo_payload.[ch]` vendored idlc 0.10.5 ile **bir kez** üretilip birinci-parti kaynak olarak commit'lenir — 0.10.5 C API'si `dds_create_topic` için IDL'den üretilmiş `dds_topic_descriptor_t` ister, elle descriptor yazılamaz. B-020'ın "elle tanımlı opaque `octet sequence`" kararı böyle refinlandı; Java bağımlılığı ve ikinci serileştirme katmanı hâlâ yok. Yeniden üretme komutu + deterministiklik: [maldds/gen/README.md](maldds/gen/README.md). (Uygulama 2026-11-30, kayıt 2026-12-05.)
