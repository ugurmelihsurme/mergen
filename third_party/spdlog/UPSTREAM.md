# spdlog (vendored)

- Orijin: https://github.com/gabime/spdlog
- Tag: `v1.14.1` · Lisans: **MIT** (`LICENSE`)
- Arşiv: `https://github.com/gabime/spdlog/archive/refs/tags/v1.14.1.tar.gz`
  - sha256: `1586508029a7d0670dfcb2d97575dcdc242d3868a259742b69f100801ab4e16b`
- Alınan kısım: **yalnızca `include/spdlog/`** (header-only kullanım). Kaynak
  ağacı/test/örnekler alınmadı — deploy paketine kaynak kod girmez.
- Yamalar: **yok.**
- Neden spdlog: header-only (air-gap build için ayrı CMake hedefi gerekmez),
  C++11 yeterli, çapraz platform (MSVC/MinGW/GCC), hazır sink'ler:
  `rotating_file_sink` (JSONL dosya → Filebeat/Fluent Bit/Vector), `udp_sink_st`
  (RFC 5426 syslog), `tcp_sink_st` (RFC 6587 framed syslog → Splunk/QRadar/ELK),
  `stdout_sink`. Şema/alan sözlemesi bizde: `maldds/mo_log_fields.c`
  (RFC 5424 başlığı + JSON escaping + severity eşlemesi; birim testli),
  spdlog yalnızca seviyeleme/dönüştürme/taşıma katmanı.
- Derleme notu: `SPDLOG_HEADER_ONLY` tanımlıdır; ek `libspdlog` derlenmez.
  Windows'ta winsock shim spdlog içinde gelir (`-lws2_32` gerekir).
- Yayınlanan arayüze sızmaz: yalnızca `maldds/` içinde kullanılır; public header
  `include/momaldds/mo_log.h` saf C'dir.
