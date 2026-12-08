# ARCHITECTURE — mo_dds_app

> Üst doküman: [PLAN.md](PLAN.md) · Gereksinimler: [REQUIREMENTS.md](REQUIREMENTS.md) · Vendor: [VENDOR.md](VENDOR.md)

## Katmanlar
```
┌────────────────────────────────────────────────┐
│ Faz 3: REST JSON sunucu / facade lib (moMalDDS)│
├────────────────────────────────────────────────┤
│ maldds_core (transport-bağımsız)               │
│  • mal_message ⇄ payload serializasyonu        │
│  • Policy/Router engine                        │
│  • Reporting (JSONL + stats)                   │
├─────────────────┬──────────────┬───────────────┤
│ malzmq (vtable) │ maldds_cyclone│ maldds_fastdds│
│ (vendor libzmq) │ (vendor cdds) │ (vendor fastdds)
└─────────────────┴──────────────┴───────────────┘
        CNES çekirdek: malutil → malattributes → mal → malbinary
```

**Faz 2a durumu (2026-12-06): TAMAM ✅** — Cyclone backend veri taşıyor (B-021 ✅),
eşleme chunk'lı büyük payload'a kadar doğrulandı (B-022 ✅) ve **pubsub+invoke demoları
aynı senaryoyu Cyclone üzerinden geçiriyor** (B-023 ✅ — REQ-FUNC-03):
`maldds/backend_cyclone.c` vtable'ı registry'de (`MO_TRANSPORT_DDS_CYCLONE=ON` →
`libddsc.a`). Topic opaque `octet sequence`; descriptor bir seferlik idlc artifact'i
(`maldds/gen/` — build codegen çalıştırmaz, PLAN Kararlar #6). MAL başlık+gövde
`maldds/mo_dds_core.c` v1 zarfı ("MODS" + sürüm + malbinary) ile payload'a eşlenir;
eşiği (8192 B, `MO_DDS_CHUNK_THRESHOLD`) aşan zarf **MODC dış çerçevesine** sarılır
(17 B başlık + v1 baytları; chunk'lar bitişik dilim; decode magic'e göre dallanır —
v1 sözleşmesi bayt-bayt korunur). DDS-XTypes/Java bağımlılığı ve ikinci serileştirme
katmanı yok. **Cyclone 0.10.5 kuralı:**
NULL tampon `dds_take` sample'ı reader-loan'dır — `dds_return_loan` ile geri verilir,
`dds_sample_free` asla (double-free; kanıt: CHANGELOG 2026-12-05). Ayrıntı:
[third_party/cyclonedds/UPSTREAM.md](third_party/cyclonedds/UPSTREAM.md).

## Backend vtable (B-012 — `include/momaldds/backend_ops.h`, uygulandı)
```c
typedef struct mo_backend_ops {
    const char *name;   /* "zmq" | "cyclone" | "fastdds" */
    int  (*create)(mo_backend_t*, const char *host, const char *port,
                   mo_service_map_t service_map); /* not bound yet */
    int  (*start)(mo_backend_t*);                 /* bind; may block (zloop) */
    int  (*stop)(mo_backend_t*);
    void (*destroy)(mo_backend_t*);
    mal_ctx_t *(*mal_ctx)(mo_backend_t*);         /* wired CNES binding */
    int  (*stats)(mo_backend_t*, mo_backend_stats_t*);   /* REQ-REP-01 (optional) */
} mo_backend_ops_t;
```
- CNES `mal_binding` API'si (pubsub/invoke servisleri) core tarafında kalır; vtable yalnızca **transport seçim/yaşam döngüsü/ölçüm** sözleşmesidir. mesaj yolları mal_ctx üzerinden CNES fonksiyon pointer'larıyla akar — vtable mesaj başına yolda değildir.
- ZMQ ilk backend: `maldds/backend_zmq.c` mevcut `malzmq` ctx/header yapısını sarar.
- **service_map (B-012):** `mo_backend_create_ex(..., "<uri><port>" girişli harita)`;
  malzmq'ın varsayılan URI→socket eşlemesi çok-süreçli kurulumda trafiği gönderene geri
  döndürür (tek port varsayımı). ZMQ backend bu haritayı `malzmq_mapping_uri_t` köprüsüyle
  çözer; süreç bind portu `MO_ZMQ_BIND_PORT`. Faz 2c'de `mo_dds_router.json` bu seçeneğin
  yerini alacak.

## Demo (B-013 — `demo/mo_pubsub_demo`; B-023 — Cyclone varyantı)
Üç ayrı süreç (broker 6700 / subscriber 6702 / publisher 6704, kanonik URI tabanı 6666):
```sh
U=malzmtp://localhost:6666/pubsub_app; M="--map=$U/broker=6700 --map=$U/myconsumer=6702 --map=$U/myprovider=6704"
MO_ZMQ_BIND_PORT=6700 mo_pubsub_demo --role broker     --port 6666 $M
MO_ZMQ_BIND_PORT=6702 mo_pubsub_demo --role subscriber --port 6666 $M
MO_ZMQ_BIND_PORT=6704 mo_pubsub_demo --role publisher  --port 6666 $M
```
**Cyclone varyantı (B-023 ✅):** `--backend cyclone` + `MO_DDS_DOMAIN=<id>`; `--map`
gerekmez (DDS kendi discovery'sini yapar). Actor'lar `demo/pthread_actor` shim'i ile
pthread üzerinde koşar (cyclone ağacında czmq/malactor yok; demo kaynakları değişmez):
```sh
D=42
MO_DDS_DOMAIN=$D mo_pubsub_demo --role broker     --backend cyclone
MO_DDS_DOMAIN=$D mo_pubsub_demo --role subscriber --backend cyclone
MO_DDS_DOMAIN=$D mo_pubsub_demo --role publisher  --backend cyclone
# invoke: MO_DDS_DOMAIN=$D mo_invoke_demo --role provider|consumer --backend cyclone
```
CNES semantiği: subscriber, publisher PUBLISH'lamadan önce REGISTER olmalı — broker
yalnız kayıtlı subscriber'ları NOTIFY eder. QoS: RELIABLE + TRANSIENT_LOCAL + KEEP_ALL
(`backend_cyclone.c`) — CNES ilk mesajı initialize() içinde, discovery eşleşmeden önce
yazıyor; varsayılan best-effort/volatile örneği sessizce düşürür (B-023 kök-nedeni).
Çıkışta (Ctrl-C) backend tx/rx/error sayaçları basılır → B-042 JSONL raporlamasının örneğidir.

## Policy Engine (Faz 2c — **B-041/B-042 tamamlandı**)
Karar sinyalleri (öncelik sırası): **explicit override → tip kuralı (area/service/operation) → boyut eşiği (default 8192 B) → QoS kısıtı → sağlık/fallback**.
Implementasyon: `include/momaldds/mo_policy.h` + `maldds/mo_policy.c` (saf mantık, testli) + `maldds/mo_policy_config.c` (cJSON adapter) + `tools/mo_router_probe` (inceleme aracı). Ayrıntı ve gerçek çıktılar: **[docs/MO_ROUTER.md](docs/MO_ROUTER.md)**.
Config `config/mo_dds_router.json`:
```json
{
  "backends": { "cyclone": {"enabled": true, "domain": 0, "supports_qos3": false},
                "fastdds": {"enabled": true, "domain": 0, "supports_qos3": true},
                "zmq":     {"enabled": true, "supports_qos3": true} },
  "default_policy": { "size_threshold_bytes": 8192,
                      "prefer_small": "cyclone", "prefer_large": "fastdds" },
  "type_rules": [ { "match": {"area":1,"service":2,"operation":5},
                    "backend": "fastdds", "reason": "pdu-bind-large-blob" } ],
  "fallback": { "enabled": true, "error_rate_threshold": 0.1, "window_sec": 10 },
  "reporting": { "log_file": "mo_routing.jsonl", "stats_window_sec": 5 }
}
```
Sıkılık kuralları: bilinmeyen anahtar yok sayılır; tipi yanlış bilinen anahtar **reddedilir** (mesaj anahtarı söyler); `backends` bölümü varsayılan tabloyu **değiştirir**; kural yalnız tanımlı backend'e işaret edebilir; tablolar kırpılmaz. `override_backend="auto"` = tercih yok (HTTP/JSON çağrıları için).
**Bilinen sınır:** Cyclone ve FastDDS discovery düzlemleri ayrıdır; otomatik seçim uygulama içi yönlendirmedir — karşı uçlar ya her iki transportu da dinler ya da köprü düğümü kurulur. Bu, fallback tasarımının 1. maddesi olarak dokümante. ~~Ayrıca karar ≠ kayıt~~ **B-042'de teslim edildi:** karar (`mo.routing.decide`) ve pencere özeti (`mo.routing.stats`) demo süreçlerinin gerçek gönderim yolunda üretiliyor; çalışma-zamanı bağlantısı ve canlı kanıt: [docs/MO_ROUTER.md §5](docs/MO_ROUTER.md#5-çalışma-zamanı-bağlantısı-b-042) (`scripts/check_routing.sh`).

## Raporlama şeması (REQ-REP-01)
Karar kaydı (JSONL, mesaj başına 1 satır):
```json
{"ts":"...","msg_id":8291,"interaction":"PUBSUB","service":"MtcDmOperator.PDU-BIND",
 "size_bytes":49152,"backend":"fastdds","decision":"size_threshold","latency_us":412,"status":"ok"}
```
Backend özet (pencereli, `stats_window_sec`):
```json
{"ts":"...","backend":"cyclone","state":"healthy","tx":10234,"rx":871,"errors":0,
 "p50_us":95,"p99_us":310,"fallback_events":2}
```

## Dizin yapısı (hedef)
`third_party/` (tüm 3P kaynak + `compat/` MSVC shim) · `ccsdsmo_malc_plusdds/` (CNES vendor) · `maldds/` (core+backend'ler) · `include/momaldds/` (public) · `config/` · `scripts/` · `deploy/<platform>/` (çıktı, gitignore) — ayrıntı: [DEPLOY.md](DEPLOY.md)
