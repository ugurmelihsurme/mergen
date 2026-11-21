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

## Backend vtable (Faz 1'de tanımlanır — `include/momaldds/backend_ops.h`)
```c
typedef struct mo_backend_ops {
    const char *name;                            /* "zmq" | "cyclone" | "fastdds" */
    int  (*init)(mo_backend_t*, const mo_backend_cfg_t*);
    int  (*publish)(mo_backend_t*, const mal_message*, const mo_route_hint_t*);
    int  (*subscribe)(mo_backend_t*, const mal_filter_t*, mo_msg_cb, void*);
    int  (*invoke)(mo_backend_t*, const mal_message*, mo_reply_cb, void*);
    int  (*stats)(mo_backend_t*, mo_backend_stats_t*);   /* REQ-REP-01 */
    void (*destroy)(mo_backend_t*);
} mo_backend_ops_t;
```
- CNES `mal_binding` API'si (pubsub/invoke servisleri) core tarafında kalır; vtable yalnızca **transport seçim/yaşam döngüsü/ölçüm** sözleşmesidir.
- ZMQ ilk backend: mevcut `malzmq` ctx/endpoint yapısı sarmalanır → takılabilirlik Faz 1'de kanıtlanır.

## Policy Engine (Faz 2c)
Karar sinyalleri (öncelik sırası): **explicit override → tip kuralı (area/service/operation) → boyut eşiği (default 8192 B) → QoS kısıtı → sağlık/fallback**.
Config `config/mo_dds_router.json`:
```json
{
  "backends": { "cyclone": {"enabled": true, "domain": 0},
                "fastdds": {"enabled": true, "domain": 0},
                "zmq":     {"enabled": true} },
  "default_policy": { "size_threshold_bytes": 8192,
                      "prefer_small": "cyclone", "prefer_large": "fastdds" },
  "type_rules": [ { "match": {"area":1,"service":2,"operation":5},
                    "backend": "fastdds", "reason": "pdu-bind-large-blob" } ],
  "fallback": { "enabled": true, "error_rate_threshold": 0.1, "window_sec": 10 },
  "reporting": { "log_file": "mo_routing.jsonl", "stats_window_sec": 5 }
}
```
**Bilinen sınır:** Cyclone ve FastDDS discovery düzlemleri ayrıdır; otomatik seçim uygulama içi yönlendirmedir — karşı uçlar ya her iki transportu da dinler ya da köprü düğümü kurulur. Bu, fallback tasarımının 1. maddesi olarak dokümante.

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
