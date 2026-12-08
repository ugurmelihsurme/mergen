# MO_LOG — yapısal loglama ve SIEM'e verme (B-070)

> Üst doküman: [PLAN.md](../PLAN.md) · API: [`include/momaldds/mo_log.h`](../include/momaldds/mo_log.h) · Testler: `tests/test_log_fields.cpp`, `tests/test_log_syslog.cpp`

## 1. Neden üç katman

| Katman | Dosya | Sorumluluk |
|---|---|---|
| Arayüz | `include/momaldds/mo_log.h` | Saf C API. Çağrıcı (core, backend, Faz-3 REST sunucusu) hangi kütüphanenin yazdığını bilmez. |
| Şema | `maldds/mo_log_fields.{h,c}` | **Wire formatı**: timestamp, seviye adı, JSON kaçışı, RFC 5424 başlığı. Saf fonksiyonlar, bağımlılıksız, birim testlerle kilitli. |
| Adapter | `maldds/mo_log_spdlog.cpp` | Seviye filtreleme, sink'ler (stdout / dönen dosya / UDP / TCP), flush. Vendored **spdlog 1.14.1** (header-only). |

Bu bölünmenin tek nedeni var: **adapter değişirse SIEM sorgusu bozulmamalı.** JSON/RFC5424 çıktısını üreten kod spdlog'a bağımlı olmadığı için, yarın spdlog yerine başka bir şey geçse de Splunk/QRadar dashboard'ları aynı alanları görür — ve bu iddia `ctest` ile test ediliyor.

## 2. Açılış: loglama varsayılan olarak KAPALIDIR

`mo_log_init*()` çağrılmadan hiçbir kayıt üretilmez (`mo_log_enabled()` → 0). Demo/daemon proses başında `mo_app_log_start()` çağırır; operatör ortam değişkeni vermediyse sadece varsayılanlar (stdout, `text`, `INFO`) geçerli olur.

### Ortam değişkenleri

| Değişken | Alabileceği değerler | Varsayılan | Not |
|---|---|---|---|
| `MO_LOG_LEVEL` | `emerg alert crit err warning info debug` (+ `error/critical/notice/informational/trace` takma adları) | `info` | Bu seviye **ve daha kritik** kayıtlar yazılır (sysylog numaralandırması: küçük = kritik). |
| `MO_LOG_FORMAT` | `text` \| `json` \| `rfc5424` | `text` | Bilinmeyen değer → `text` (log asla susmaz). |
| `MO_LOG_FILE` | yol | — (kapalı) | Set edilirse dönen dosya sink'i eklenir. |
| `MO_LOG_MAX_BYTES` | sayı | `10485760` (10 MiB) | Rotasyon eşiği. |
| `MO_LOG_MAX_FILES` | sayı | `5` | `app.log.1 … .5` tutulur → kapalı ağda disk dolu kalmaz. |
| `MO_LOG_SYSLOG` | `host` veya `host:port` | — (kapalı) | Collector adresi. |
| `MO_LOG_SYSLOG_PROTO` | `udp` \| `tcp` | `udp` | `tcp` = RFC 6587 octet-counted. |
| `MO_LOG_APP` | isim | program adı | JSON `app` / syslog APP-NAME. |
| `MO_LOG_HOST` | isim | `gethostname()` | JSON `host` / syslog HOSTNAME. |
| `MO_LOG_FACILITY` | `0`–`23` | `16` (`local0`) | Sadece `rfc5424` PRI değerini etkiler. |

Bilinmeyen değer **yok sayılır** — bozuk bir deploy konfigürasyonu logu susturmamalı veya süreci düşürmemeli.

## 3. Kayıt şeması

Her kayıtta şu alanlar vardır (üç formatta da aynı anlamlarla):

| Alan | JSON | RFC 5424 | Anlamı |
|---|---|---|---|
| `ts` | `"ts"` | TIMESTAMP | ISO8601 UTC, ms: `2026-11-21T18:48:26.333Z` |
| `severity` | `"severity":"INFO"` | PRI + SD `severity=` | Syslog seviye adı (0–7) |
| `event` | `"event"` | MSGID + SD `event=` | **Sorgunun anahtarı** — değişmez noktalı kimlik |
| `app` | `"app"` | APP-NAME | Proses kimliği |
| `host` | `"host"` | HOSTNAME | Makine |
| `pid` | `"pid"` | PROCID | Process id |
| `msg` | `"msg"` (sonda) | MSG | İnsan okunur metin |
| ek alanlar | `"backend":"zmq"` | SD `param=` | Çağrıcının verdiği anahtar/değer |

**Rezerv anahtarlar:** `ts, severity, event, app, host, pid, msg, facility`. Bir çağrıcı bu isimlerle alan geçerse kayıt **çift anahtar** üretmesin diye alan atılır (`mo_log_key_is_reserved()`). Örnek: transport kendi bind adresini `host` diye loglamaya çalıştı — şimdi `bind_host` kullanıyor ve formatter bu sınıf hatayı genel olarak engelliyor.

### Örnek kayıtlar (canlı çalıştırmadan)

```json
{"ts":"2026-11-22T07:41:01.430Z","severity":"NOTICE","event":"mo.process.start","app":"mo-demo","host":"fedora","pid":49864,"role":"broker","log_targets":"file:/tmp/mo_siem.jsonl stdout","log_format":"json","msg":"mo_pubsub_demo starting as broker"}
{"ts":"2026-11-22T07:41:01.431Z","severity":"NOTICE","event":"mo.transport.backend.start","app":"mo-demo","host":"fedora","pid":49864,"backend":"zmq","bind_host":"localhost","bind_port":"6700","uri_port":"6666","service_map":"custom","msg":"starting malzmq transport on localhost:6700"}
```

```
<133>1 2026-11-22T07:41:06.537Z fedora mo-demo 49931 mo.transport.backend.start [mo@32473 severity="NOTICE" event="mo.transport.backend.start" backend="zmq" bind_host="localhost" bind_port="6700" uri_port="6666" service_map="custom"] starting malzmq transport on localhost:6700
```

## 4. Olay kataloğu (`event`)

`event` alanı SIEM saved search'in anahtarıdır; **metin (`msg`) değişir, event değişmez.** Yeni event eklerken bu tabloyu da güncelle.

| `event` | Seviye | Nerede | Alanlar |
|---|---|---|---|
| `mo.process.start` | NOTICE | `demo/src/app_log.c` | `role`, `log_targets`, `log_format` |
| `mo.process.stop` | NOTICE | `demo/src/app_log.c` | `role`, `stats` (`tx=.. rx=.. errors=..`), `fallback_events` |
| `mo.transport.backend.start` | NOTICE | `maldds/backend_zmq.c` | `backend`, `bind_host`, **`bind_port` = soketin gerçekten bağlandığı port**, `uri_port` = URI taban portu, `service_map` |
| `mo.transport.backend.start_failed` | ERR | `maldds/backend_zmq.c` | `backend`, `rc` |
| `mo.transport.backend.stop` | NOTICE | `maldds/backend_zmq.c` | `backend` |
| `mo.transport.route.unmapped` | WARNING | `maldds/backend_zmq.c` | `uri`, `port`, `reason` — **çok süreçli çalışmada `--map` eksikse trafiğin sessizce kendi portuna dönmesinin tek göstergesi** |
| `mo.routing.decide` | INFO (redd: WARNING) | `maldds/mo_router_emit.c` (B-042; demo gönderim yolu `demo/src/app_router.c` üzerinden besler) | `backend` (gerçek taşıyıcı), `policy_backend` (motorun tercihi), `decision` (`override/type_rule/size_threshold/qos/fallback/unavailable`), `reason`, `size_bytes`, `area`, `service`, `operation`, `qos`, `interaction`, `msg_id`, `latency_us`, `status`, `fell_back` — **yönlendirme kararlarının sorgulanabilir kalıtı** |
| `mo.routing.stats` | INFO | `maldds/mo_router_emit.c` (B-042; pencere kapanışı + süreç sonu flush) | `backend`, `state`, `tx`, `rx`, `errors`, `p50_us`, `p99_us`, `fallback_events`, `window_sec` — **pencere bazlı sağlık özeti** |
| `mo.routing.probe` | DEBUG | `tools/mo_router_probe.c` | config özeti (backend/kural/eşik sayısı) |
| `mo.log.unnamed` | — | formatter | `event` geçilmemişse placeholder |

Faz 2c policy/router (`mo.routing.*`) ve Faz 3 REST (`mo.api.*`) event'leri eklendiğinde bu tablo büyür.

## 5. SIEM entegrasyonu

### A) JSON + dosya (önerilen; kapalı ağa en uygun)

```bash
MO_LOG_FORMAT=json MO_LOG_FILE=/var/log/mo/mo.jsonl ./mo_pubsub_demo --role broker
```

- **Filebeat / Fluent Bit / Vector / Loki**: `json` parser + `ts` alanını `@timestamp` yap. Kayıt tek satır, multiline birleştirme gerekmez.
- Her kayıt anında flush edilir; tail'leyen shipper bekleyen satır göremez. Disk senkron maliyeti bilinçli seçim, transport'u etkilemez.
- Elastic için önerilen eşleme: `event.action = event`, `process.pid = pid`, `host.name = host`.

### B) Syslog (Splunk / QRadar / ArcSight)

```bash
MO_LOG_FORMAT=rfc5424 MO_LOG_SYSLOG=siem.internal:514 ./mo_pubsub_demo --role subscriber
```

- UDP 514 varsayılan; TCP collector için `MO_LOG_SYSLOG_PROTO=tcp` (RFC 6587 octet-counted).
- SD-ID **`mo@32473`** (32473 = IANA "documentation" PEN'i; private SD-ID için geleneksel seçim). QRadar/ARCSIGHT ayrıştırıcıları bu SD elementine kurulur.
- Facility `local0` (16) → `local0.*` kuralı ile collector'a yönlendirilir.
- Windows'ta UDP/TCP sink'i `ws2_32` ister; `mo_dds` hedefi bunu otomatik linkler.

### C) İnsan gözü

`MO_LOG_FORMAT=text` (varsayılan) + stdout: `ts SEVERITY [app:pid] event k=v | msg`.

### Saved search örnekleri

```
# Transport bir daha hiç başlamadıysa:
event="mo.transport.backend.start_failed"

# Kayıp --map (yanlış port haritası) — sessiz veri kaybının öncüsü:
event="mo.transport.route.unmapped"

# Proses kaç mesaj görmüş (uyarı eşiği buna kurulur):
event="mo.process.stop" | table host, role, stats, fallback_events
```

## 6. Programatik kullanım (C)

```c
#include "momaldds/mo_log.h"

mo_log_init_env("mo_api_server");                    /* env'den okur */

mo_log_write(MO_LOG_INFO, "mo.api.request", "handled %s in %u us", path, us);

mo_log_field_t f[2];
f[0].key = "backend";   f[0].value = "fastdds";
f[1].key = "area";      f[1].value = "1";
mo_log_write_fields(MO_LOG_WARNING, "mo.routing.fallback", f, 2,
                    "moved %s traffic to %s", svc, "cyclone");

mo_log_shutdown();                                    /* flush + sink kapat */
```

Kurallar:
- Pahalı metin üretme: `if (mo_log_enabled(MO_LOG_DEBUG)) { ... }` ile koru.
- `fields` içindeki dizeler çağrı boyunca geçerli olmalı (kopyalanmaz).
- Loglama **asla süreci düşürmez**: sink açılamazsa stderr'e uyarı yazılır, transport çalışmaya devam eder.
- `mo_log_init` tekrar çağrılabilir (config'i yeniden okuyan REST sunucusu için sink'ler değişir).

## 7. Testler ve bilinen sınırlar

- `tests/test_log_fields.cpp` — JSON şeması, kaçışlar, **rezerv anahtar regresyonu**, ölç/truncate sözleşmesi.
- `tests/test_log_syslog.cpp` — RFC 5424 PRI + HEADR + SD kaçışı, NIL (`-`) yer tutucuları, text biçimi.
- `tests/test_service_map.cpp`, `tests/test_map_args.cpp` — routing/CLI saf mantığı.
- Çalıştırma: `ctest` (veya `./build-zmq/tests/mo_unit_tests`). Bu testler **ağ/disk gerektirmez**; format sözleşmesi burada kilitlidir.
- **Canlı bağlantı kontrolü:** `scripts/check_logging.sh [build-dir]` — üç rolü gerçekten çalıştırır, yazılan JSON'u satır satır parse edip **çift anahtar** avlar, sonra UDP collector açıp RFC 5424 kayıtlarının gerçekten teslim edildiğini doğrular (SIEM olmadan SIEM testi). Portlar OS'tan alınır, paralel çalışmaya izin verir; deploy sonrası smoke test olarak da çalıştırılabilir.

Bilinen sınırlar (bilinçli):
- **`stats` (`tx/rx/errors`) iki kaynaktır.** ZMQ backend'de mesajlar `mal_ctx` üzerinden doğrudan aktığı için vtable sarmalayıcısının kendi görüşü hâlâ `0` döner; gerçek sayaçlar B-042'de uygulama seviyesindeki gönderim yolu notlarından (`mo_app_router_note_tx/rx` → `mo_backend_t.stats`) beslenir — `mo.process.stop` kaydı artık gerçek tx/rx gösterir. Bu, yalnızca demo süreçlerinin notladığı yolları kapsar: vendor içindeki başka bir gönderim yolu notlanmazsa sayaçlar onu görmez (sessizlik tespiti hâlâ collector tarafındaki ingest boşluğuyla yapılabilir).
- **Kayıt başına flush** → yüksek mesaj hızında disk I/O ölçümü Faz 2c benchmark'ına bağlanmalı (gerekirse batch/async sink).
- syslog sink **best-effort**'tur (UDP kaybolabilir; TCP'de collector düşerse kayıt düşer). Güvenilebilir teslim (persistent queue / RELP) kapsam dışı — SIEM tarafının collector'ı buna göre seçilmeli.
- TLS (RFC 5425 / 6514) **yok**; kapalı ağda genellikle syslog-ng/collector tarafında tünellenir.
- Kayıt başına satır üst limiti 4 KiB; aşan `msg`/alanlar kesilir (truncate Snprintf sözleşmesiyle ölçülebilir: formatter'ın döndürdüğü değer yazılan uzunluktan büyükse kesilmiştir).
- Saat sistemi UTC varsayar; `ts` üretiminde clock skew düzeltmesi yapılmaz (SIEM tarafında `ts`'e güven, ingest time'a değil).
