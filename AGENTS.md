# AGENTS.md — bu repoda onay beklemeden çalışma protokolü

> Tek kaynak: [BACKLOG.md](BACKLOG.md) **📍 NEREDEYİZ** bölümündeki `SIRADAKİ İŞ`.
> Bu dosya "hangi işe, nasıl, ne zaman sormadan geçilir" sorusunun cevabıdır. Kullanıcıya
> "ne yapayım?" diye sormak yerine buradaki döngü çalıştırılır.

## Giriş noktası (tek komut)
```bash
bash scripts/resume.sh
```
Çıktı: git durumu · **sıradaki iş (ID + kabul kriteri + bağımlılık)** · hazır build ağaçları ·
kanıt kapısı komutu. Yeni bir oturum bununla başlar; önceki konuşmaya ihtiyaç duymaz.

## Bir maddenin tamamlanma döngüsü
1. `bash scripts/resume.sh` → hangi iş, hangi kabul kriteri, hangi ilk komut.
2. **TDD:** önce guard'ı/testi yaz ve **kırmızı** olduğunu gör; sonra kodu yeşile getir.
   (Kanıt: bu depoda B-041, B-020 ve kayıt gözden geçirmesi böyle yapıldı.)
3. `bash scripts/verify.sh` → **kanıt kapısı**. Kırmızıysa madde DONE değildir; yeşile getir.
4. Kayıtları güncelle: BACKLOG maddesi `[x]` + `kanıt:` (komut + çıktı), ilgili REQ durumu,
   CHANGELOG girdisi, gerekli doküman (VENDOR/DEPLOY/ARCHITECTURE).
5. `bash scripts/advance_next.sh <B-XXX> "<kısa gerekçe>"` → işaretçiyi **birlikte** taşır
   (BACKLOG `SIRADAKİ İŞ` + PLAN `Sonraki iş`), açık olmayan maddeye taşımayı reddeder.
6. Commit: `type(scope): özet (B-XXX)` — bir madde = en az bir commit; vendor/build gibi
   çıktı üretmeyen işlerde de commit atlanmaz.

Sıradaki madde de aynı döngüyle başlar. Döngü, `verify.sh` yeşil ve kayıtlar tutarlı olduğu
sürece **kullanıcıya sorulmadan** tekrarlanır.

## Yeniden planlama (1 saat kuralı)

Kural (kullanıcının): **bir saat içinde hiçbir madde tamamlanmadıysa kod yazmayı bırak,
plana dön ve ilerlemeyi engelleyen unsurları çıkar.**

- Saat **git'ten türetilir**, elle tutulmaz: `scripts/stall_check.sh`, BACKLOG.md geçmişinde
  `[x]` sayısını artıran son commit'i bulur (hangi madde, ne zaman) ve aradan geçen süreyi
  ölçer. Ayrı durum dosyası yok → çürüyemez; git'te olmayan tamamlama, tamamlanmamıştır.
- `resume.sh` bu saati her oturumun başında gösterir; `scripts/watchdog.sh`
  (veya `scripts/systemd/` birimleri) kimse bakmasa da zamanlayarak yoklar.
- `stall_check.sh` **rc=2** (TIKANMA) → **kod yazma**, sırayla:
  1. raporu oku — engeller *sıradaki işe* göre yargılanır; "sırayı bekleyenler" bilgi,
     eylem listesi değil;
  2. `PLAN.md` **"Engeller ve yeniden planlama"** bölümüne bir satır yaz: tarih · süre ·
     kök neden · karar;
  3. engeli kaldır: madde böl/sıralama değişir, eksik madde eklenir veya bağımlılık
     kırılır — sıra değiştiyse `bash scripts/advance_next.sh <B-XXX> "yeniden plan: …"`;
  4. `bash scripts/verify.sh --quick` yeşil → döngüye dön.
- Kök-neden kuralı: **`[x]` üretilmeyen commit bir planlama kusurudur.** Bir saatte
  commit var ama tamamlama yoksa, o iş planlanmamıştı → önce madde yap, sonra sırala.
  (İlk vaka B-016, 2026-11-22 — kural, saatin ilk tetiklenmesinden çıktı.)
- Bu bir ctest testi **değildir** (bkz. `stall_check.sh` başlığı): geçen süre bir build
  hatası değildir; rc=2 yalnızca "implement edenden plancuya geç" der. `check_tracking.sh`
  mekanizmanın parçalarını (bu bölüm dâhil) var mı diye denetler, süreyi değil.

## Sormadan YAPILMAZ (dur, kullanıcıya tek net soru)
Bunlar geri dönüşü pahalı veya dış dünyaya bağlı; "sormadan devam" bunları kapsamaz:
- **root/sudo** gerektiren kurulum (ör. `mingw64-gcc-c++`, B-004)
- **ağ erişimi**: yeni 3. parti kaynağı indirmek, vendor sürümünü yükseltmek
  (mevcut vendor ağacıyla yapılabilecek her şey serbest)
- **yıkıcı git**: history yeniden yazma, force push, tag/branch silme
- **kapsam değişikliği**: backlog'da olmayan büyük iş, lisans değişikliği,
  kamuya açık API'yi (B-051) geri uyumsuz kırma
- **aynı hata 3 denemede çözülmedi** → dur, kanıtı (komut + çıktı) raporla; etrafından
  dolanarak yeşile boyama yok

## Sormadan YAPILIR (kararlar zaten kilitli — tekrar sorulmaz)
- Statik link varsayılanı, C11 + `MO_CXX_STANDARD=17`, çıktı `deploy/<platform>/`
- Vendor disiplini: `third_party/` birebir + `UPSTREAM.md` + yama yok ([VENDOR.md](VENDOR.md))
- Kilitli sürümler: czmq **3.0.2**, Cyclone DDS **0.10.5**, spdlog 1.14.1, cJSON 1.7.18,
  Catch2 2.13.10 · **idlc/Java codegen yok** (opaque `octet sequence`)
- Test ekleme/genişletme, guard yazma, doküman eşitleme, kayıt düzeltme, aralıklı commit

## Dur duraklar (kırmızı gördüğünde yapılacak)
| Kırmızı | Yapılacak |
|---|---|
| `scripts/verify.sh` | Önce yeşile getir; DONE deme, işaretçiyi ilerletme |
| `scripts/check_tracking.sh` | **Kayıtları** düzelt (script'i değil): sayı, `kanıt:`, `sonraki:`, işaretçi |
| `scripts/check_vendor_complete.sh` | Eksik vendor dosyasını `git add -f`; ignore kalıbını düzelt |
| `scripts/check_test_hygiene.sh` | Testi `std::string(...)`/`strcmp` ile içerik kıyaslayacak şekilde düzelt |
| Yukarıdaki "sormadan yapılmaz" listesi | Tek net soru sor, cevabı bekle |

## Neden böyle
- **Tek kaynak:** "sıradaki iş" iki dokümanda yazılıysa kaçınılmaz olarak çelişir;
  `advance_next.sh` ikisini birlikte taşır, `check_tracking.sh` çelişkiyi kırmızı yapar.
- **Kanıt kapısı:** "DONE" bir görüş değil, tekrar üretilebilir bir komut çıktısıdır.
- **Bayat ağaç, sahte kanıttır:** test kaydı olmayan bir build ağacında `ctest` "0 test" der;
  `verify.sh --quick` bunu **BAYAT** olarak yazar ve kanıt saymaz. Aynı şekilde
  `check_test_hygiene.sh` vardır çünkü bir kez ölçüldü: `const char *` == literal **adres**
  kıyaslar — statik build'de yanlışlıkla geçer, shared build'de kırılır (B-015).
- **Açık sınırlar:** sınırsız özerklik, sessiz kapsam kayması demektir; yukarıdaki liste
  özerkliğin *nerede bittiğini* yazar. Sınırın içinde sormak, hız kaybıdır.
