# İşletim Sistemleri Projesi — R4 Nihai Deney Sonuçları ve Değerlendirme Raporu

## 1. Deney Ortamı ve Protokol
- **Depo / Dal:** `/home/proje/Projects/Isletim-Proje-R3` (`integration-r3`, `HEAD=839971d`, `MERGE_HEAD=fb6f8c3`)
- **Donanım:** AMD Ryzen 7 5800 8-Core / 16-Thread (`x86_64`, L3 32 MiB)
- **İşletim Sistemi:** Ubuntu 26.04.1 LTS (WSL2, Linux `6.18.40.1-microsoft-standard-WSL2`)
- **Derleyici ve Bayraklar:** `gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0` — `-std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -pthread`
- **Protokol:** 5 senaryo (`D1`–`D5`) × 3 bağımsız sıralı tekrar × 60 sn = **15 deney**; aynı optimize release binary (`uretici_tuketici`), sessiz mod (`-s`), `timeout 90s`.
- **Bütünlük:** Tüm kaynak, binary ve config SHA-256 değerleri `experiment_environment.txt` ve `experiment_manifest.json` içinde kaydedildi; deney sonrası config SHA-256 doğrulaması 5/5 `OK` verdi.

## 2. 15 Deneyin Bireysel Sonuçları

| Senaryo | Tekrar | Çıkış | Süre (sn) | İlk Üretim | Ara Üretim | Nihai Tüketim | Throughput (öğe/sn) | Ort. Bekleme (ms) | Thread Ort. Bloke (ms) | Deadlock (WFG) | Kilit ZA | CPU (%) | Kalan | Yarım | Korunum |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| D1 | 1 | 0 | 60.066 | 11914 | 0 | 11914 | 198.35 | 0.003 | 12.54 | 0 | 0 | 0.63 | 0 | 0 | TUTARLI |
| D1 | 2 | 0 | 60.057 | 11912 | 0 | 11912 | 198.34 | 0.004 | 17.31 | 0 | 0 | 0.69 | 0 | 0 | TUTARLI |
| D1 | 3 | 0 | 60.060 | 11918 | 0 | 11918 | 198.43 | 0.001 | 4.01 | 0 | 0 | 0.55 | 0 | 0 | TUTARLI |
| D2 | 1 | 0 | 60.054 | 59570 | 0 | 59570 | 991.95 | 0.006 | 26.09 | 0 | 0 | 2.58 | 0 | 0 | TUTARLI |
| D2 | 2 | 0 | 60.055 | 59540 | 0 | 59540 | 991.42 | 0.008 | 40.23 | 0 | 0 | 3.07 | 0 | 0 | TUTARLI |
| D2 | 3 | 0 | 60.055 | 59570 | 0 | 59570 | 991.92 | 0.006 | 27.67 | 0 | 0 | 2.60 | 0 | 0 | TUTARLI |
| D3 | 1 | 0 | 60.050 | 17796 | 169 | 17786 | 296.19 | 1.349 | 6928.50 | 1 | 1 | 1.29 | 10 | 0 | TUTARLI |
| D3 | 2 | 0 | 60.053 | 17877 | 116 | 17867 | 297.52 | 1.294 | 6676.19 | 0 | 0 | 1.36 | 10 | 0 | TUTARLI |
| D3 | 3 | 0 | 60.053 | 17788 | 131 | 17778 | 296.04 | 1.352 | 6938.84 | 1 | 1 | 1.45 | 10 | 0 | TUTARLI |
| D4 | 1 | 0 | 60.070 | 4796 | 0 | 4796 | 79.84 | 57.511 | 39439.48 | 0 | 0 | 0.56 | 0 | 0 | TUTARLI |
| D4 | 2 | 0 | 60.063 | 4796 | 0 | 4796 | 79.85 | 57.514 | 39442.25 | 0 | 0 | 0.49 | 0 | 0 | TUTARLI |
| D4 | 3 | 0 | 60.060 | 4796 | 0 | 4796 | 79.85 | 57.508 | 39437.91 | 0 | 0 | 0.49 | 0 | 0 | TUTARLI |
| D5 | 1 | 0 | 60.057 | 1200 | 2364 | 1200 | 19.98 | 79.105 | 47051.09 | 0 | 0 | 0.38 | 0 | 0 | TUTARLI |
| D5 | 2 | 0 | 60.062 | 1200 | 2382 | 1200 | 19.98 | 78.673 | 47029.76 | 0 | 0 | 0.40 | 0 | 0 | TUTARLI |
| D5 | 3 | 0 | 60.057 | 1200 | 2338 | 1200 | 19.98 | 79.711 | 47065.53 | 0 | 0 | 0.41 | 0 | 0 | TUTARLI |

## 3. Senaryo Bazlı İstatistiksel Özet (Ortalama ± SD [Min, Maks])

| Senaryo | Throughput (öğe/sn) | Ort. Bekleme (ms) | Thread Ort. Bloke (ms) | CPU (%) | WFG Deadlock |
|---|---:|---:|---:|---:|---:|
| **D1** (2P/2C, A[6], 10ms) | `198.38 ± 0.05` `[198.34, 198.43]` | `0.003 ± 0.001` | `11.29 ± 6.74` | `0.62 ± 0.07` | `0.00` |
| **D2** (10P/10C, A[20], 10ms) | `991.76 ± 0.29` `[991.42, 991.95]` | `0.007 ± 0.001` | `31.33 ± 7.75` | `2.75 ± 0.28` | `0.00` |
| **D3** (deadlock:1, A[5], B[5]) | `296.58 ± 0.82` `[296.04, 297.52]` | `1.331 ± 0.032` | `6847.84 ± 148.75` | `1.37 ± 0.08` | `0.67 ± 0.58` `[0, 1]` |
| **D4** (4P@50ms, 10C@10ms) | `79.85 ± 0.01` `[79.84, 79.85]` | `57.511 ± 0.003` | `39439.88 ± 2.20` | `0.51 ± 0.04` | `0.00` |
| **D5** (2P@100ms, döngülü A↔B) | `19.98 ± 0.00` `[19.98, 19.98]` | `79.163 ± 0.521` | `47048.79 ± 17.99` | `0.39 ± 0.02` | `0.00` |

## 4. Bilimsel Değerlendirme
1. **Ölçeklenebilirlik (D1 → D2):** Thread sayısı 5 kat (4 → 20), tampon kapasitesi 6 → 20 artırıldığında verim `198.38` → `991.76` öğe/sn ile tam **5.00x** ölçeklenmiştir (teorik üst sınır olan 1000 öğe/sn'nin %99.2'si). Koşul değişkeni tabanlı uyku sayesinde CPU kullanımı %2.75 düzeyinde kalmıştır.
2. **Gerçek Deadlock ve Kurtarma (D3):** `deadlock:1` modunda C3 (`A→B`) ve C4 (`B→A`) zıt kilit sırasıyla doğal olarak 3 tekrarın 2'sinde gerçek WFG döngüsü oluşturmuştur (Tekrar 1 ve 3'te `1` gerçek deadlock + `1` kurtarma zaman aşımı; Tekrar 2'de `0`). Deadlock oluşan tekrarlarda verim (`296.19` ve `296.04`) deadlock oluşmayan tekrara (`297.52`) göre hafif düşüş göstermiştir.
3. **Tüketici Açlığı (D4):** Üretici hızının 50 ms'ye düşürülmesi (teorik tavan 80 öğe/sn) verimi `79.85` öğe/sn'ye sabitlemiş; 10 hızlı tüketici sürenin ~%92'sini boş tampon bekleyerek geçirmiştir (`thread_maks_bloke ≈ 55.2 sn`, `CPU = %0.51` — meşgul bekleme yok).
4. **Döngülü Aktarım ve Throughput Ayrımı (D5):** 60 sn'de ortalama `1200` ilk üretim ve `2361.3` ara aktarım gerçekleşmiş; throughput yalnızca nihai tüketim (`1200`) üzerinden `19.98` öğe/sn olarak doğru ölçülmüştür. 31-bit taşmasız aritmetikle hiçbir taşma veya muhasebe sapması oluşmamıştır.
5. **Öğe Korunumu:** 15 deneyin tamamında `ilk_uretim == nihai_tuketim + tamponda_kalan + yarim_aktarim` %100 doğrulanmıştır (`15/15 TUTARLI`, `0` başarısız deney).

## 5. Grafikler
- `charts/throughput_comparison.svg`
- `charts/wait_and_block_comparison.svg`
- `charts/cpu_and_deadlock_comparison.svg`
- `charts/item_flow_accounting.svg`
