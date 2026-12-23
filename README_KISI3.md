# İşletim Sistemleri — Kişi 3 bağımsız taslak
Bu paket yalnızca yardımcı fonksiyonlar, performans ölçümü, bağımsız testler ve beş deneyin taslak konfigürasyonunu içerir. Ödevin tamamı değildir. Diğer üyelerin kaynak dosyaları yoktur: bütün projenin derlenmesi, gerçek deneylerin koşulması ve teslim doğrulaması henüz yapılmadı.

## Bağımsız test
Linux/WSL, C11, POSIX threads, GNU Make:
```sh
make -f Makefile.kisi3-test test
make -f Makefile.kisi3-test clean
```
Bu Makefile, asıl proje Makefile'ını değiştirmez.

## Entegrasyon sözleşmesi (taslak)
- Ana thread, çalışanlar başlamadan önce `log_baslat(stdout)` veya dosya akışı ile logu başlatır; tüm iş parçacıkları toplandıktan sonra `log_bitir()` çağırır. Akışı açan thread, log_bitir sonrasında kapatır. Thread kimliği ve biçimlendirilmiş log mesajı satır sonu içermemelidir. Bir satırın tek yazımı bir mutex ile korunur. Log içinde uygulamaya ait kilitler alınmaz.
- Her thread için `thread_metrics_t` başlatılır. Çalışan yalnız kendi kaydına yazar; ana thread `pthread_join` sonrasında okur. Böylece canlı sayaçlar okunmaz. `thread_id` belleği özetin sonuna kadar geçerli olmalıdır.
- Üreticinin başarılı tampon eklemesi `ilk_uretim`, ara tüketicinin başarılı çıkarma/eklemesi sırasıyla `ara_tuketim` / `ara_uretim`, son tüketicinin tamamlanan işlemi `nihai_tuketim` sayılır.
- Kaynak, dolu/boş tampon beklemeleri monotonik zaman aralığıyla `metrics_bekleme` üzerinden ölçülür. Normal üretim/tüketim simülasyon uykusu kaynak beklemesi değildir. Aynı iç içe bekleme aralığı iki kez sayılmaz. Kapanışta tamamlanan veya kesilen beklemeler de kapatılır; deneyin ölçüm penceresi dışında kalan süreler hesaba katılmaz. İş parçacığı bloke süresi diğer thread'lerin süreleriyle paralel olabilir.
- Deadlock izleyici aynı döngü sürdüğü müddetçe tekrar saymaz; bağımsız olay sayısı kapanışta özete geçirilir.
- Deney başlangıç/bitiş monotonik ve süreç CPU saati farkları kullanılır. Asıl ölçüm penceresi 60 saniye; başlatma, rapor yazma ve kapanış ölçümü ayrı tutulur. Kapanışta tamamlanan işlemlerin deney penceresi dışına taşmaması diğer modüllerle doğrulanmalıdır.
- Throughput = nihai tüketim / ölçülen süre (öğe/sn). Ortalama bekleme = toplam bekleme / bekleme olayı sayısı (ms). Bloke süreleri thread başına raporlanır. Deadlock sıklığı = benzersiz olay sayısı / süre (olay/sn). CPU kullanımı = süreç CPU süresi / duvar süresi × 100; birden çok çekirdekte %100'ü aşabilir.
- `metrics_ozet` ile toplama, `metrics_yaz` ile okunabilir ve ayrıştırılabilir özet üretilir. Bu arayüzü Kişi 1/2'nin mevcut başlıklarına göre birlikte kesinleştir.
- Deney konfigürasyonları yönerge parametrelerine göre hazırlandı. D3'teki `deadlock:1` anahtarı ile C3/C4'ün zıt kilit alma davranışı Kişi 2'nin parser/izleyici tasarımına bağlıdır; D3 henüz entegrasyon testi görmedi.

## Doğrulama kapsamı
- C11, -Wall -Wextra -Wpedantic -Werror ile bağımsız derleme.
- 8 thread × 300 kayıt: satır bütünlüğü, sıra, eşsiz kayıt ve tam kayıt sayısı.
- Monotonik saat, nanosleep, CPU saati, metrik hesapları, ara aktarımın throughput'a dahil edilmemesi, boş sonuç, hatalı aralık ve taşma.
- ThreadSanitizer ile bağımsız test; AddressSanitizer/UndefinedBehaviorSanitizer ile bağımsız test (bu ortamda LeakSanitizer çalışmadığı için sızıntı denetimi yapılmadı).
- Tüm sisteme ait performans değerleri henüz yoktur; gerçek 60 saniyelik deneyler için ortak repo ve çalışan ana modüller gerekir.
