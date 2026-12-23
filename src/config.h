/*
 * config.h
 * --------------------------------------------------------------
 * Yapılandırma (config) dosyasından okunan bilgilerin tutulduğu yapılar.
 *
 * Bu dosya Kişi 1 (thread'ler) ile Kişi 2 (config okuyucu) arasındaki
 * ORTAK SÖZLEŞMEDİR:
 *   - Kişi 2, config.c içinde config_oku() fonksiyonunu yazar ve
 *     dosyayı okuyup aşağıdaki Ayarlar yapısını doldurur.
 *   - Kişi 1, producer.c / consumer.c / main.c içinde bu yapıyı kullanır.
 * Yapıda değişiklik gerekirse iki taraf birlikte karar vermelidir.
 *
 * Örnek config dosyası ve yapıya nasıl yansıdığı:
 *   A[22]      -> tamponlar[0] = { "A", 22 }
 *   B[12]      -> tamponlar[1] = { "B", 12 }
 *   t:20       -> sure_sn = 20
 *   P1>A       -> { "P1", URETICI,  giris=-1, cikis=0 (A) }
 *   A>C1       -> { "C1", TUKETICI, giris=0 (A), cikis=-1 }
 *   B>C3>A     -> { "C3", TUKETICI, giris=1 (B), cikis=0 (A) }
 *   P1:2       -> P1'in sure_ms = 2
 *   deadlock:1 -> kilitlenme_modu = 1   (Deney 3 için eklenen satır)
 * --------------------------------------------------------------
 */
#ifndef CONFIG_H
#define CONFIG_H

#define MAKS_TAMPON      8    /* En fazla tampon sayısı (A, B, ...)   */
#define MAKS_THREAD     64    /* En fazla iş parçacığı sayısı          */
#define AD_UZUNLUK      16    /* Tampon / thread adı için en fazla uzunluk */
#define TAMPON_YOK      -1    /* giris/cikis alanında "tampon yok" değeri */

/* İş parçacığının türü */
typedef enum {
    URETICI,      /* Sadece üretir:  P1>A            */
    TUKETICI      /* Tüketir, istenirse ayrıca üretir: A>C1 veya B>C3>A */
} ThreadTuru;

/* Bir tamponun ayarları: "A[22]" satırı */
typedef struct {
    char ad[AD_UZUNLUK];   /* "A", "B", ...           */
    int kapasite;          /* Köşeli parantezdeki sayı */
} TamponAyari;

/* Bir iş parçacığının ayarları */
typedef struct {
    char ad[AD_UZUNLUK];   /* "P1", "C3", ...                                   */
    ThreadTuru tur;        /* URETICI veya TUKETICI                             */
    int giris_tampon;      /* Tükettiği tamponun tamponlar[] indeksi, yoksa -1  */
    int cikis_tampon;      /* Ürettiği tamponun tamponlar[] indeksi, yoksa -1   */
    int sure_ms;           /* "P1:2" satırındaki süre (ms)                      */
} ThreadAyari;

/* Config dosyasının tamamı */
typedef struct {
    int tampon_sayisi;
    TamponAyari tamponlar[MAKS_TAMPON];

    int sure_sn;           /* "t:20" -> programın çalışma süresi (saniye) */

    int thread_sayisi;
    ThreadAyari threadler[MAKS_THREAD];

    int kilitlenme_modu;   /* "deadlock:1" varsa 1, yoksa 0 */
} Ayarlar;

/*
 * Config dosyasını okur ve 'a' yapısını doldurur.  [Kişi 2 yazacak]
 * Başarılıysa 0, hata varsa -1 döner ve hatayı ekrana yazar
 * (örn. "Satir 5: bilinmeyen tampon 'C'").
 */
int config_oku(const char *dosya_adi, Ayarlar *a);

/* Okunan ayarları ekrana düzgün biçimde yazar (kontrol amaçlı). [Kişi 2] */
void config_yazdir(const Ayarlar *a);

#endif /* CONFIG_H */
