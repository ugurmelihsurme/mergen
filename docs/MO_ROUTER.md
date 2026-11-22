# MO_ROUTER — yönlendirme politikası (B-041)

> Üst doküman: [PLAN.md](../PLAN.md) · Mimari: [ARCHITECTURE.md](../ARCHITECTURE.md#policy-engine-faz-2c) · API: [`include/momaldds/mo_policy.h`](../include/momaldds/mo_policy.h) · Config: [`config/mo_dds_router.json`](../config/mo_dds_router.json) · Testler: `tests/test_policy.cpp`, `tests/test_policy_config.cpp` · Araç: `tools/mo_router_probe`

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

## 5. Bilinen sınırlar (dürüstçe)

- **Karar ≠ kayıt.** Bu modül mesajı taşımaz, latency/status alanlarını üretmez; bunlar
  gerçek gönderim yolunda (B-042) eklenecek. Kayıt şeması şimdiden sabit.
- **Config'te "enabled" olmak, backend'in var olduğu anlamına gelmez.** Cyclone ve Fast DDS
  henüz vendor edilmedi (B-020/B-030). Router entegrasyonu, karar verilen backend'i
  **kayıtlı backend'lerle** kesiştirmek zorunda; probe bunu bilerek yapmaz (config'i denetler).
- **Discovery düzlemleri ayrıdır:** politika uygulama-içi yönlendirmedir; karşı uçlar her iki
  taşıyıcıyı dinlemeli ya da bir köprü düğümü kurulmalı (ARCHITECTURE "Policy Engine").
- Eşik (8192 B) **kalibre edilmemiştir** — B-043 benchmark'ı bu sayıyı ölçümle değiştirecek.
