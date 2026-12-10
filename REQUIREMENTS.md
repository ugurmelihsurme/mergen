# REQUIREMENTS — mo_dds_app

> Gereksinimler `B-xxx` backlog ID'lerine bağlıdır. Geri indeks: [BACKLOG.md](BACKLOG.md) · Bağlam: [PLAN.md](PLAN.md) · Tasarım: [ARCHITECTURE.md](ARCHITECTURE.md)

Durum kodları: ⏳ TODO · 🔨 IN_PROGRESS · ✅ DONE (kanıtıyla)

| ID | Gereksinim | Faz | Backlog | Durum |
|---|---|---|---|---|
| REQ-DOC-01 | Birbirine linkli dokümantasyon seti + % ilerleme takibi | 0 | [B-000](BACKLOG.md#b-000) | ✅ |
| REQ-DOC-02 | Tüm proje dokümantasyonu İngilizce (kök README + planlama/kurulum dokümanları + docs/ + UPSTREAM); guard jetonları İngilizce | 0 | [B-071](BACKLOG.md#b-071) | ⏳ |
| REQ-BUILD-01 | `cmake --build` tek ağaçta `malutil→malattributes→mal→malbinary→malsplitbinary` derler (install-prefix bootstrap döngüsü olmadan) | 0 | [B-001](BACKLOG.md#b-001) | ✅ |
| REQ-BUILD-02 | MAL Binary encode/decode roundtrip testi çalışır, exit 0 | 0 | [B-002](BACKLOG.md#b-002) | ✅ |
| REQ-BUILD-03 | Statik (varsayılan) ve shared link; Release+Debug | 0 | [B-003](BACKLOG.md#b-003) | ✅ |
| REQ-VEND-01 | Tüm 3. parti bağımlılıklar kaynak olarak repoda; build internet istemez | 0+ | [B-010](BACKLOG.md#b-010), [B-020](BACKLOG.md#b-020), [B-030](BACKLOG.md#b-030) | ⏳ |
| REQ-PORT-01 | Windows-portable kaynak (compat shim: sys/time.h vb.); MinGW cross-compile smoke geçer | 0 | [B-004](BACKLOG.md#b-004) | ⛔ BLOCKED (root kurulumu: `sudo dnf install mingw64-gcc-c++ mingw64-libstdc++`) |
| REQ-DEP-01 | ZMQ transport modülü (`malzmq`) derlenir, backend vtable'ını uygular | 1 | [B-011](BACKLOG.md#b-011), [B-012](BACKLOG.md#b-012) | ✅ |
| REQ-FUNC-01 | PubSub demosu: 2 süreç, ZMQ üzerinden Update/Subscribe | 1 | [B-013](BACKLOG.md#b-013) | ✅ |
| REQ-FUNC-02 | Invoke demosu: request/invoke/response, ZMQ | 1 | [B-014](BACKLOG.md#b-014) | ✅ |
| REQ-ARCH-01 | `dds_backend_ops` vtable arayüzü tanımlı; backend'ler takılabilir | 1 | [B-012](BACKLOG.md#b-012) | ✅ |
| REQ-LOG-01 | Yapısal loglama: saf C API, JSON + RFC 5424 (UDP/TCP) sink, env konfig; şema birim testlerle kilitli, teslim canlı doğrulanmış; SIEM sorgusu adapter'dan bağımsız | 1+ | [B-070](BACKLOG.md#b-070) | ✅ |
| REQ-TEST-01 | Birim test altyapısı: Catch2 vendor + `tests/` + ctest; saf mantık testleri her konfigürasyonda koşar; canlı transport davranışı demo'lar + kanıt scriptlerinde | 1 | [B-015](BACKLOG.md#b-015) | ✅ |
| REQ-PROC-01 | Süreç: kanıt kapısı (`verify.sh`) + sormadan ilerleme (`resume`/`advance_next`) + 1 saatlik tıkanma yoklaması (git'ten türetilen saat) + yeniden planlama prosedürü | 1 | [B-016](BACKLOG.md#b-016) | ✅ |
| REQ-FUNC-03 | Cyclone DDS backend: pubsub+invoke aynı demo üzerinden | 2a | [B-023](BACKLOG.md#b-023) (B-021/022 parçalar) | ✅ |
| REQ-FUNC-04 | Fast DDS backend (C wrapper): pubsub+invoke | 2b | [B-031](BACKLOG.md#b-031) | ⏳ |
| REQ-FUNC-05 | Policy engine: boyut eşiği + tip kuralları + override + fallback (`config/mo_dds_router.json`) | 2c | [B-041](BACKLOG.md#b-041) | ✅ |
| REQ-REP-01 | Raporlama: JSONL karar kayıtları + backend sağlık/stat JSON penceresi | 2c | [B-042](BACKLOG.md#b-042) | ✅ |
| REQ-FUNC-06 | Eşik kalibrasyonu: küçük/büyük mesaj benchmark'ı | 2c | [B-043](BACKLOG.md#b-043) | ⏳ |
| REQ-API-01 | Facade C API (`moMalDDS`): init/publish/subscribe/invoke/register — DDS/MAL tipi sızmaz | 3 | [B-051](BACKLOG.md#b-051) | ⏳ |
| REQ-API-02 | REST JSON sunucu: `/v1/messages`, `/v1/streams/.../poll`, `/v1/stats`, `/v1/policy` — NiFi InvokeHTTP/GetHTTP uyumlu | 3 | [B-052](BACKLOG.md#b-052) | ⏳ |
| REQ-DEPLOY-01 | `deploy/<platform>/` self-contained paket (include/lib/bin/config, `find_package(moMalDDS)`); zip üretimi | 3 | [B-061](BACKLOG.md#b-061) | ⏳ |
| REQ-DEPLOY-02 | Kapalı ağda sadece derleyiciyle build doğrulanır (Windows'ta MinGW smoke, Linux native) | 3 | [B-062](BACKLOG.md#b-062) | ⏳ |
| REQ-LIC-01 | THIRD_PARTY_NOTICES.md deploy paketine girer | 3 | [B-063](BACKLOG.md#b-063) | ⏳ |

## Kabul kuralı
Bir REQ ancak ilgili backlog maddesi **kanıt linkiyle** (komut + çıktı/dosya yolu) `[x]` işaretlendiğinde DONE sayılır. Kanıtsız DONE yok.
