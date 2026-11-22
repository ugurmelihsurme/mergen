# UPSTREAM — czmq (C binding for ZeroMQ)

- Orijin: https://github.com/zeromq/czmq (GitHub tag archive)
- Sürüm/tag: **v3.0.2** — CNES malzmq/maltcp, czmq **3.x** API'sine göre yazılmış
  (zctx/zsocket/zloop/zpoller/zhash/zmsg). czmq 4.x bu API'yi SİLDİ; 3.0.8 release
  asset'leri GitHub'dan kaldırıldığı için 3.x serisinin mevcut en güncel tag'i alındı
  (3.0.2→3.0.8 farkı patch seviyesi; malzmq'nin kullandığı API'ler 3.0.2'de mevcut).
- İndirme URL'si: https://github.com/zeromq/czmq/archive/refs/tags/v3.0.2.tar.gz
- SHA256 (tag archive): `e56f8498daf70310b31c42669b2f9b753c5e747eafaff6d4fdac26d72a474b27`
  (2026-11-22 yeniden indirilip doğrulandı: `diff -rq` repodaki ağaçla arşiv arasında
  **yalnızca** aşağıdaki farkları gösterir — kaynak dosyalarda değişiklik YOK)
- Ağaç farkı (arşive göre, tamamı): 7 adet `.gitignore` **çıkarıldı** (kök, bindings/qml,
  builds/msvc{,/vs2010,/vs2012}, include, packaging/nuget — upstream'in kendi git
  metadata'sı; `czmq_selftest*` kalıbı CMake'in koşulsuz istediği `src/czmq_selftest.c`'yi
  sessizce repodan düşürüyordu → taze clone ZMQ ile configure edemezdi, 2026-11-22'de
  bulundu ve dosya geri eklendi), `src/foreign/sha1/sha1.o` **çıkarıldı** (upstream'in
  arşive yanlışlıkla girdiği derleme çıktısı), `UPSTREAM.md` **eklendi** (bu dosya).
- Lisans: MPL-2.0 (bkz. LICENSE)
- Uygulanan yamalar: YOK — entegrasyon üst CMakeLists'te: FindZeroMQ cache
  short-circuit (ZEROMQ_INCLUDE_DIRS/ZEROMQ_LIBRARIES), ClangFormat modül shim'i
- Build bayrakları: BUILD_SHARED_LIBS üst projeden gelir (OFF → libczmq.a)
- Tutarlılık: `scripts/check_vendor_complete.sh` (ctest `vendor_complete`) bu ağacın
  git'te eksiksiz olmasını denetler.