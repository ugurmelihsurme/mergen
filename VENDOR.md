# VENDOR — 3. parti bağımlılık envanteri

> Üst doküman: [PLAN.md](PLAN.md) · Kural: build internet görmez; her kaynak kendi LICENSE'ı ile gelir. Lisans özeti deploy paketindeki `THIRD_PARTY_NOTICES.md`'e derlenir (B-063).

| Kaynak | Sürüm | Lisans | Amaç | Durum / Not |
|---|---|---|---|---|
| CNES libccsdsmo (mal, malattributes, malutil(clog), malbinary, malsplitbinary, malzmq, maltcp, malactor) | 2016 kopya | MIT | CCSDS MO çekirdeği | ✅ repoda (`ccsdsmo_malc_plusdds/`); `maltcp` Windows'ta kapalı (pthread) |
| ZeroMQ (libzmq) | 4.3.5 | MPL-2.0 | `malzmq` transport | ⏳ B-010 — `third_party/libzmq/`; `-DENABLE_LIBSODIUM=OFF -DWITH_TLS=OFF` (CURVE yok; kapalı ağda kabul) |
| Eclipse Cyclone DDS | seçilecek | EPL-2.0 | Cyclone backend | ⏳ B-020 |
| eProsima Fast DDS + fastcdr + foonathan_memory | seçilecek | Apache-2.0 | FastDDS backend | ⏳ B-030 (en ağır; opsiyon kapalıysa derlenmez) |
| cpp-httplib | seçilecek | MIT | REST facade (Faz 3) | ⏳ B-052 (tek header, `third_party/`) |
| `third_party/compat/` | yerli | MIT | MSVC shim: `sys/time.h`, `unistd` ayrıştırmaları | ⏳ B-004 |

## Kurallar
1. Vendor edilen her dizine `UPSTREAM.md` konur: orijin URL, tag/commit, alınan tarih, uygulanan yamalar (patch dosyası olarak yanına).
2. System package **linklenmez** (Fedora'daki libzmq.so.5 vb. kullanılmaz) — her zaman `third_party` kaynağından build edilen hedefe bağlanır.
3. Derleme bayrakları bu tabloda tutulur; bayrak değişimi VENDOR.md revizyonu gerektirir.
4. `maltcp`/`malactor` derlemeye dahil edilmez (varsayılan opsiyon kapalı) — pthread/actor bağımlılığını yaymamak için.
