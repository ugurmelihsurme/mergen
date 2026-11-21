# UPSTREAM — czmq (C binding for ZeroMQ)

- Orijin: https://github.com/zeromq/czmq (GitHub tag archive)
- Sürüm/tag: **v3.0.2** — CNES malzmq/maltcp, czmq **3.x** API'sine göre yazılmış
  (zctx/zsocket/zloop/zpoller/zhash/zmsg). czmq 4.x bu API'yi SİLDİ; 3.0.8 release
  asset'leri GitHub'dan kaldırıldığı için 3.x serisinin mevcut en güncel tag'i alındı
  (3.0.2→3.0.8 farkı patch seviyesi; malzmq'nin kullandığı API'ler 3.0.2'de mevcut).
- İndirme URL'si: https://github.com/zeromq/czmq/archive/refs/tags/v3.0.2.tar.gz
- SHA256: (tag archive) `file: /tmp/czmq302.tar.gz alındı; repo'ya paket olarak girmedi`
  NOT: tag arşivleri yeniden üretilebildiğinden resmi .tar.gz checksum'u yoktur;
  repodaki ağaç 2026-11-21 tarihli v3.0.2 tag çıktısıdır.
- Lisans: MPL-2.0 (bkz. LICENSE)
- Uygulanan yamalar: YOK — entegrasyon üst CMakeLists'te: FindZeroMQ cache
  short-circuit (ZEROMQ_INCLUDE_DIRS/ZEROMQ_LIBRARIES), ClangFormat modül shim'i
- Build bayrakları: BUILD_SHARED_LIBS üst projeden gelir (OFF → libczmq.a)