# Catch2 (vendored)

- Orijin: https://github.com/catchorg/Catch2
- Tag: `v2.13.10` (2022-10-16) — **v2 kasıtlı**: tek header (`single_include/catch2/catch.hpp`)
  olduğundan build sistemi gerekmez ve C++11 ile derlenir; v3 çoklu-header + CMake
  paketi ve C++14 ister. Depo `CMAKE_CXX_STANDARD 11` kullanıyor.
- Alınan dosya: `single_include/catch2/catch.hpp`
  - sha256: `3725c0f0a75f376a5005dde31ead0feb8f7da7507644c201b814443de8355170`
  - Kaynak: `https://raw.githubusercontent.com/catchorg/Catch2/v2.13.10/single_include/catch2/catch.hpp`
- Lisans: BSL-1.0 (`LICENSE.txt`) → `THIRD_PARTY_NOTICES.md`'e girer (B-063).
- Yamalar: **yok**. Dosya olduğu gibi kullanılır; test hedefleri
  `tests/CMakeLists.txt` içinde `add_test` ile kaydedilir (ctest).
- Kullanım kuralı: yalnızca `tests/` altında. Üretilen kütüphaneler (deploy
  paketi) Catch2'ye bağlanmaz — test framework'u yayınlanan arayüzün parçası değildir.
