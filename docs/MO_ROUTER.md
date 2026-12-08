# MO_ROUTER — yönlendirme politikası (B-041) + raporlama (B-042)

> Üst doküman: [PLAN.md](../PLAN.md) · Mimari: [ARCHITECTURE.md](../ARCHITECTURE.md#policy-engine-faz-2c) · API: [`include/momaldds/mo_policy.h`](../include/momaldds/mo_policy.h) + [`include/momaldds/mo_router.h`](../include/momaldds/mo_router.h) · Config: [`config/mo_dds_router.json`](../config/mo_dds_router.json) · Testler: `tests/test_policy.cpp`, `tests/test_policy_config.cpp`, `tests/test_router.cpp` · Araç: `tools/mo_router_probe` · Canlı kanıt: `scripts/check_routing.sh`

## 1. Neden saf fonksiyon

`mo_policy_decide()` bir mesajın **hangi taşıyıcıyla** gideceğine karar verir; mesajı taşımaz.
Girdi: config + istek + sağlık anlık görüntüsü. Çıktı: backend adı + karar kimliği + gerekçe.
Ne soket, ne saat, ne JSON, ne ayırma (allocation) — bu yüzden karar davranışı `ctest` ile
saniyeler içinde kilitlenebiliyor ve backend'ler (ZMQ/Cyclone/FastDDS) geldikçe **değişmiyor**.

Config yükleme ayrı bir adapter'dır (`maldds/mo_policy_config.c` + cJSON). cJSON'un
değişmesi karar davranışını etkileyemez: testler JSON'u değil `mo_policy_decide`'ı bağlar.

## 2. Karar sinyalleri (öncelik sırası)

| # | `decision` | Ne zaman | Not |
|---|---|---|---|
| 1 | `override` | İstek `override_backend` taşıyor ve o backend kullanılabilir | Acil kaçış kapısı. `"auto"` = tercih yok (HTTP/JSON çağrıları için). |
| 2 | `type_rule` | area/service/operation üçlüsüne uyan **ilk** kural | Kural `reason`'ı karar kaydına taşınır. |
| 3 | `size_threshold` | `size_bytes <= threshold` → `prefer_small`, üstü → `prefer_large` | Eşik **dahil**: 8192 B hâlâ "küçük". |
| 4 | `qos` | `qos_level >= 3` (onaylı etkileşim) ve seçilen backend ack veremiyor | Kabiliyetli backend yoksa mesaj **reddedilir** — QoS sessizce düşürülmez. |
| 5 | `fallback` | Seçilen backend kapalı ya da (fallback açıkken) sağlıksız | Önce karşı boyut tercihi, sonra tablodaki ilk kullanılabilir backend. `fell_back=1`. |
| — | `unavailable` | Hiçbir backend kullanamıyor | `backend=""`, dönüş `-1`. Uydurma yok. |

Kullanılabilirlik tek bir yükleme bağlıdır:

- `enabled=0` olan backend **hiçbir** adımda seçilmez (config gerçeği).
- Sağlık yalnızca `fallback.enabled=1` iken yönlendirmeyi değiştirir. Sağlık kaydı
  olmayan backend sağlıklı sayılır (rapor gelmemesi bütün router'ı durdurmamalı).
- `healthy=0` **veya** `error_rate >= error_rate_threshold` → sağlıksız (eşik dahil).

## 3. Config dosyası

`config/mo_dds_router.json` — şema:

| Anahtar | Tip | Anlamı |
|---|---|---|
| `backends.<name>.enabled` | bool (varsayılan `true`) | Kapalı backend'e hiç yönlendirilmez |
| `backends.<name>.supports_qos3` | bool (varsayılan `false`) | QoS 3 (ack) taşıyabilir mi |
| `backends.<name>.domain` | sayı | Backend'e özgü, policy görmezden gelir |
| `default_policy.size_threshold_bytes` | pozitif tam sayı | Varsayılan 8192 |
| `default_policy.prefer_small` / `prefer_large` | isim | Varsayılan `cyclone` / `fastdds` |
| `type_rules[].match.{area,service,operation}` | tam sayı, eksik = joker | `-1` de jokerdir |
| `type_rules[].backend` | isim | **`backends` içinde tanımlı olmalı** |
| `type_rules[].reason` | metin | Karar kaydına taşınır (48 karaktere kırpılır) |
| `fallback.enabled` | bool | Sağlık nedeniyle yeniden yönlendirme |
| `fallback.error_rate_threshold` | 0..1 | Sağlıksızlık eşiği |
| `fallback.window_sec`, `reporting.*` | — | Runtime katmanı için; policy okumaz |

Belgelenmiş sıkılık kuralları:

- **Bilinmeyen anahtar yok sayılır** → yeni config eski binary'de de yüklenir.
- **Tipi yanlış bilinen anahtar reddedilir**, mesaj anahtarı söyler
  (`default_policy.size_threshold_bytes: expected a number`).
- **`backends` bölümü varsayılan tabloyu değiştirir** (eklemez). Dosya "neyin var olduğu"nun
  tek yetkilisidir; aksi hâlde yalnız cyclone yazan bir dosya fastdds'i sessizce açık bırakırdı.
- **Kural, tanımlı olmayan backend'e işaret edemez** (`type_rules[0].backend: 'ciclone' is not
  declared in backends`). Yazım hatası runtime'da asla eşleşmez — bu "rastgele yönlendirme"
  gibi görünür, o yüzden yükleme hatasıdır.
- **Tablolar sessizce kırpılmaz**: 16 kuraldan fazlası reddedilir.
- Yükleme başarısızsa `cfg` **varsayılanlara döner**; yarım yüklenmiş politika olmaz.

## 4. İnceleme: `mo_router_probe`

Politikayı canlı sistem olmadan sorar; aynı karar kaydını üretir:

```sh
cmake --build build-zmq --target mo_router_probe
./build-zmq/tools/mo_router_probe --size 512                    # küçük
./build-zmq/tools/mo_router_probe --size 49152                  # büyük
./build-zmq/tools/mo_router_probe --size 100 --area 1 --service 2 --operation 5
./build-zmq/tools/mo_router_probe --size 256 --qos 3
./build-zmq/tools/mo_router_probe --size 256 --unhealthy cyclone:0.5
./build-zmq/tools/mo_router_probe --backend zmq --size 100
```

Gerçek çıktılar (2026-11-22):

```
backend=cyclone  decision=size_threshold reason=-                          fell_back=0
backend=fastdds  decision=size_threshold reason=-                          fell_back=0
backend=fastdds  decision=type_rule      reason=pdu-bind-large-blob        fell_back=0
backend=fastdds  decision=qos            reason=-                          fell_back=0
backend=fastdds  decision=fallback       reason=preferred backend unavailable fell_back=1
backend=zmq      decision=override       reason=-                          fell_back=0
backend=-        decision=unavailable    reason=no backend available ...    fell_back=0
```

Çıkış kodları (script dostu): `0` yönlendirildi · `2` config/kullanım hatası · `3` politika reddetti.

SIEM kaydı olarak:

```sh
MO_LOG_FORMAT=json ./build-zmq/tools/mo_router_probe --size 49152
{"ts":"...","severity":"INFO","event":"mo.routing.decide","app":"mo_router_probe", ... ,
 "backend":"fastdds","decision":"size_threshold","reason":"-","size_bytes":"49152",
 "area":"any","service":"any","operation":"any","qos":"any","override":"-","fell_back":"0",
 "msg":"policy chose fastdds (size_threshold)"}
```

## 5. Çalışma-zamanı bağlantısı (B-042)

B-041 saf karar motorunu teslim etmişti; B-042 bunu demo süreçlerinin **gerçek
gönderim yoluna** bağlar. Vendor ağacına (`ccsdsmo_malc_plusdds/**`) dokunulmaz —
kayıt noktası, bir mesajın backende verildiği (ya da ondan alındığı) yerdir:

```
demo/src/mo_pubsub_demo.c ─ mo_app_router_start(backend_name, g_backend)   ← actor'lar doğmadan
    │                        (config: MO_ROUTER_CONFIG env ya da build-zamanı
    │                         varsayılan config/mo_dds_router.json)
    ├─ app dosyaları (pubsub_app_*.c, invoke_app_*.c)
    │    her testarea/mal çağrısının etrafında:
    │    t0 = mo_app_router_now_us()          (CLOCK_MONOTONIC µs)
    │    rc = <gerçek gönderim/alım>
    │    mo_app_router_note_tx(msg, rc, now_us - t0)   /  note_rx()
    │
    └─ kapanış (B-023 tek çıkış kuralı):
         mo_app_router_stop()     ← mo_app_log_stop'tan ÖNCE: son kısmi pencere
         │                           flush edilir, instance detachment
         mo_app_log_stop()         ← sink'ler kapanır
         mo_app_destroy_actor() ×N ← actor thread'leri join edilir
         mo_backend_destroy()
         mo_app_router_shutdown()  ← EN SON: router kilidi serbest bırakılır
```

Tasarım kararları:

- **İki fazlı kapanış:** `stop()` ile son `mo.routing.stats` penceresi açık sink'lere
  basılır; actor thread'leri join edilene kadar `g_started` bayrağı notları no-op'a
  çevirir (bırakılmış bir mutex'i kilitlemek UB olurdu). `shutdown()` kilidi, her şey
  bittikten sonra bırakır.
- **Tek slot:** her demo tam bir backend yaratır; router'a yalnızca o canlı backend
  kaydedilir (`mo_router_add_backend(name, backend)`), notlar bu adı atfeder. NULL
  backend'li slotlar stats aynalayamaz; policy ayrışması (§6) zaten belgelidir.
- **Broker ack/notify'ları da gönderim denemesidir** → onlar da `note_tx`'e bağlanır
  (`mal_endpoint_return_operation` / `mal_endpoint_init_operation` sarmalları). Hata
  yolu (`on_notify_error`) diff'i dar tutmak için atlandı.

### Kanıt: `scripts/check_routing.sh`

Üç rollü gerçek pubsub senaryosu (broker + publisher + subscriber, dört OS-seçimli
port, `--map` ile gerçek yanıt yönlendirmesi) `MO_ROUTER_WINDOW_SEC=1` + JSONL log
dosyasıyla çalıştırılır; dosya satır satır denetlenir:

1. her `mo.routing.decide` kaydı **katı** JSON (çift anahtar reddi) ve tam alan kümesi:
   `backend, policy_backend, decision, reason, fell_back, size_bytes, interaction,
   msg_id, latency_us, status`;
2. ≥1 `mo.routing.stats` pencere özeti;
3. tutarlılık: `Σ(stats.tx) == decide sayısı` (her sayılan gönderim denemesi tam bir
   karar üretir), `tx > 0`, `rx > 0`.

Örnek kayıtlar (testarea trafiği: area=200 → type_rule eşleşmez, karar boyut
eşiğinden; politika cyclone der, taşıyıcı zmq — §6'daki ayrışmanın canlı kanıtı):

```json
{"severity":"INFO","event":"mo.routing.decide","backend":"zmq","policy_backend":"cyclone",
 "decision":"size_threshold","reason":"","fell_back":"0","size_bytes":"16","area":"200",
 "service":"1","operation":"6","qos":"1","interaction":"PUBSUB","msg_id":"0",
 "latency_us":"38","status":"ok","msg":"sent message on zmq (size_threshold)"}
{"severity":"INFO","event":"mo.routing.stats","backend":"zmq","state":"healthy",
 "tx":"1","rx":"2","errors":"0","p50_us":"23","p99_us":"23","fallback_events":"0",
 "window_sec":"1","msg":"backend zmq: window closed"}
```

Aynı desen invoke demosunda da doğrulandı (consumer→provider `INVOKE` + provider'dan
ack/response; `decide=3, win_tx=3, win_rx=3`).

## 6. Bilinen sınırlar (dürüstçe)

- ~~**Karar ≠ kayıt.**~~ **B-042'de teslim edildi:** karar kaydı (`mo.routing.decide`)
  ve pencere özeti (`mo.routing.stats`) gerçek gönderim yolunda üretiliyor — bkz. §5.
  `reason` alanı henüz her daldan anlamlı dolmamaktadır (boyut eşiği dalında boş).
- **Config'te "enabled" olmak, backend'in var olduğu anlamına gelmez.** Cyclone ve Fast DDS
  henüz vendor edilmedi (B-020/B-030). Router entegrasyonu, karar verilen backend'i
  **kayıtlı backend'lerle** kesiştirmek zorunda; probe bunu bilerek yapmaz (config'i denetler).
  Demo yalnızca kendi canlı backend'ini kaydettiği için `policy_backend != backend`
  ayrışması normaldir (§5'teki örnek kayıt bunu gösterir).
- **Discovery düzlemleri ayrıdır:** politika uygulama-içi yönlendirmedir; karşı uçlar her iki
  taşıyıcıyı dinlemeli ya da bir köprü düğümü kurulmalı (ARCHITECTURE "Policy Engine").
- Eşik (8192 B) **kalibre edilmemiştir** — B-043 benchmark'ı bu sayıyı ölçümle değiştirecek.
