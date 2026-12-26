# Çok İş Parçacıklı Üretici–Tüketici, Kilitlenme (Deadlock) Tespiti ve Performans Ölçümü

Bu proje, POSIX Threads (`pthread`) kullanarak sınırlı tampon (bounded buffer) tabanlı çok iş parçacıklı üretici–tüketici sistemini, bekleme grafiği (Wait-For Graph — WFG) ve DFS tabanlı gerçek zamanlı kilitlenme tespitini ve kapsamlı performans ölçümünü gerçekleştiren C11 uygulamasıdır.

**GitHub deposu:** [https://github.com/AlperenCebi/Isletim-Proje](https://github.com/AlperenCebi/Isletim-Proje)

---

## 1. Gereksinimler ve Kurulum

- **İşletim Sistemi:** Linux / WSL2 Ubuntu
- **Derleyici:** GCC (C11 destekli, doğrulanan sürüm: `gcc 15.2.0`)
- **Araçlar:** GNU Make, `pthread`, `timeout` (GNU coreutils)
- **İsteğe Bağlı Doğrulama Araçları:** Valgrind (`memcheck`, `helgrind`), AddressSanitizer/UBSan, ThreadSanitizer

---

## 2. Proje Mimarisi

```text
.
├── Makefile                    # Ana derleme, test, sanitizer, Valgrind ve smoke hedefleri
├── src/
│   ├── main.c                  # Giriş noktası, sinyal yakalama, ölçüm aralığı, özet ve öğe korunumu
│   ├── buffer.c / buffer.h     # Dairesel sınırlı tampon, mutex + condvar, kilitlenme modu (tampon_aktar)
│   ├── producer.c              # Üretici iş parçacığı (ilk üretim)
│   ├── consumer.c              # Son tüketici ve ara aktarım yapan tüketici iş parçacığı
│   ├── thread_ortak.h          # İş parçacığı bağlamı ve kesilebilir bekleme yardımcısı
│   ├── config.c / config.h     # Yapılandırma dosyası ayrıştırıcısı ve doğrulaması
│   ├── deadlock.c / deadlock.h # Kaynak takip tablosu, WFG oluşturma ve DFS döngü tespiti
│   ├── deadlock_monitor.c / .h # Arka plan WFG izleyici thread'i ve mükerrer tespit engelleme
│   ├── metrics.c / metrics.h   # Performans sayaçları, throughput, bekleme/bloke ve CPU ölçümü
│   └── common/utils.c / .h     # Monotonik saat, nanosleep, thread-safe loglama ve sessiz mod
├── configs/
│   ├── D1.cfg .. D5.cfg        # 60 saniyelik 5 deney senaryosu
│   ├── ornek.txt               # Örnek yapılandırma (20 sn)
│   └── kilitlenme_test.txt     # Kısa kilitlenme testi yapılandırması (10 sn)
├── test/
│   ├── test_buffer.c           # Tampon eşzamanlılık ve tutarlılık testi
│   └── test_threads.c          # Üretici/tüketici ve kilitlenme modu entegrasyon testi
├── tests/
│   ├── test_kisi3.c            # Zamanlayıcı, thread-safe log ve metrik birim testleri
│   ├── test_config_neg.c       # D1–D5 doğrulama ve 16 negatif config testi
│   ├── test_deadlock.c         # WFG/DFS birim, mükerrer engelleme ve deterministik deadlock testleri
│   └── test_r6_metrics_analysis.c # R6: bloke thread, kaynak çekişmesi ve gerçek bloke süresi testleri
├── docs/
│   └── REPORT.pdf              # Nihai akademik proje raporu (9 sayfa)
└── results/
    ├── r4/                     # R4 deney kayıtları (korunan önceki sürüm kanıtları)
    ├── r5/                     # R5 gerçek terminal olay kayıtları ve binary eşitlik kanıtı
    └── r6/                     # R6 nihai 15 deneyin ham çıktıları, CSV, manifest, betik ve grafikler
```

---

## 3. Derleme ve Çalıştırma

### Optimize Release Derleme (Strict C11)
```bash
make all
```
Derleme bayrakları: `-std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -pthread`

### Çalıştırma
```bash
./uretici_tuketici <config_dosyasi> [-s]
```
- `-s` (sessiz mod): Ayrıntılı olay loglarını gizler; yalnızca başlangıç konfigürasyonu, sonuç tablosu, performans özeti ve öğe korunumu raporunu yazdırır.
- Çalışma sırasında `SIGINT` (`Ctrl+C`) veya `SIGTERM` sinyali ile kontrollü kapanış desteklenir.

Örnekler:
```bash
./uretici_tuketici configs/D1.cfg -s
./uretici_tuketici configs/D3.cfg -s
```

### Temizlik
```bash
make clean
```

---

## 4. Config Dosyası Biçimi

Satır içi `//` yorumları desteklenir. Desteklenen tanımlamalar:
- **Tampon tanımı:** `A[6]`, `B[5]` (pozitif tam sayı kapasite)
- **Çalışma süresi (saniye):** `t:60`
- **Kilitlenme modu (isteğe bağlı, varsayılan 0):** `deadlock:1`
- **Üretici bağlantısı:** `P1>A`
- **Son tüketici bağlantısı:** `A>C1`
- **Ara aktarım tüketicisi bağlantısı:** `A>C3>B` (giriş ve çıkış tamponu aynı olamaz)
- **Thread çalışma aralığı (ms):** `P1:10`, `C1:10`

---

## 5. Deney Senaryoları (`D1`–`D5`)

| Senaryo | Tamponlar | Thread Yapısı | Süre | Özellik |
|---|---|---|---|---|
| **D1** | `A[6]` | `2P` (10 ms), `2C` (10 ms) | 60 sn | Dengeli temel senaryo |
| **D2** | `A[20]` | `10P` (10 ms), `10C` (10 ms) | 60 sn | Yüksek eşzamanlılık ve genişletilmiş tampon |
| **D3** | `A[5]`, `B[5]` | `4P`, `3` son tüketici, `C3 (A>B)`, `C4 (B>A)` (10 ms) | 60 sn | `deadlock:1` — karşılıklı tut-ve-bekle kilitlenme modu |
| **D4** | `A[5]` | `4P` (50 ms), `10C` (10 ms) | 60 sn | Yavaş üretici / tüketici açlığı |
| **D5** | `A[5]`, `B[5]` | `2P` (100 ms), `8` döngülü ara aktarım (`A↔B`), `2` son tüketici (10 ms) | 60 sn | Döngülü ara aktarım ve yoğun açlık |

R6 kapsamında her senaryo sıralı olarak 3 kez (toplam 15 × 60 sn) çalıştırılmış; ham çıktılar, CSV tabloları, R4–R6 karşılaştırması, tekrarlanabilir çalıştırma betiği (`run_r6_experiments.sh`), SHA-256 manifesti ve SVG grafikleri `results/r6/` dizininde saklanmıştır (önceki R4 kanıtları `results/r4/` altında değiştirilmeden korunmaktadır).

---

## 6. Metrik ve Analiz Tanımları

Kod, `README.md` ve `docs/REPORT.pdf` aynı metrik tanımlarını kullanır:
- **Throughput (öğe/sn):** Yalnızca sistemden çıkışı tamamlanan `nihai_tuketim / sure_sn` (ara aktarımlar dahil edilmez).
- **Ortalama Bekleme Süresi (`ortalama_bekleme_ms`):** Pay = tüm tampon işlemlerinde geçen toplam süre (`bekleme_ns`: kilit bekleme + koşul bekleme + tampon erişimi), Payda = toplam tampon işlemi sayısı (`bekleme_sayisi`; başarılı, zaman aşımı ve kapanışta kesilen işlemler dahil; hesaplama/simülasyon uykusu hariç).
- **Gerçek Bloke Süresi (`bloke_ns` / `toplam_bloke_ms`):** Yalnızca `mutex_bekleme_ns + kosul_bekleme_ns` toplamı (kritik bölge ve hesaplama uykusu hariç, çift sayım yok).
- **Anlık Durum Analizi (`deadlock_analiz_et`):** Tutarlı anlık görüntü üzerinden üç durum ayrı ayrı tespit edilir: (A) bloke olmuş thread'ler (`KILIT_BEKLIYOR` / `KOSUL_BEKLIYOR` + süre), (B) kaynak çekişmesi (sahip + bekleyen thread'ler) ve (C) WFG/DFS gerçek deadlock döngüleri.

---

## 7. Test ve Doğrulama Komutları

```bash
make test           # Strict GCC build + 6 test grubu (buffer, threads, kisi3, config_neg, deadlock, r6)
make test-r6        # R6 kontrollü bloke thread, kaynak çekişmesi ve gerçek bloke süresi testleri (10 senaryo)
make smoke          # D1-D5 kısa (2 sn) sessiz mod duman testleri
make test-asan      # AddressSanitizer + UndefinedBehaviorSanitizer
make test-tsan      # ThreadSanitizer (veri yarışı denetimi)
make test-valgrind  # Valgrind Memcheck (bellek sızıntısı ve hata denetimi)
make test-helgrind  # Valgrind Helgrind (kilit sırası ve eşzamanlılık denetimi)
```

---

## 8. Ekip ve Modül Katkıları

- **Alaa Othman (`person1-synchronization`):** Sınırlı tampon (`buffer.c/h`), üretici/tüketici iş parçacıkları (`producer.c`, `consumer.c`, `thread_ortak.h`), ana program (`main.c`) ve `test/test_buffer.c`, `test/test_threads.c`.
- **Ahmet Hakan Çoban (`person2-deadlock`):** Config ayrıştırıcısı ve doğrulama (`config.c`), kaynak takip tablosu, WFG oluşturma ve DFS döngü tespiti (`deadlock.c/h`).
- **Alperen Çebi (`person3-performance` & `integration-r3`):** Thread-safe loglama ve monotonik zaman yardımcıları (`utils.c/h`), performans metrikleri (`metrics.c/h`), `D1`–`D5` konfigürasyonları, `tests/test_kisi3.c`, R3–R5 nihai entegrasyonu, yerel kilitlenme izleyici (`deadlock_monitor.c/h`), `Makefile`, ek doğrulama testleri ve R4 deney/raporlama süreci.
