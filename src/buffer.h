/*
 * buffer.h
 * --------------------------------------------------------------
 * Sınırlı tampon (bounded buffer) modülünün arayüzü.
 *
 * Üretici ve tüketici iş parçacıkları (thread) birbirine veriyi bu
 * tampon üzerinden aktarır. Tampon dairesel (circular) bir dizi olarak
 * tutulur ve sabit bir kapasitesi vardır.
 *
 * Senkronizasyon:
 *   - kilit       : Tampona aynı anda yalnızca bir thread'in erişmesini
 *                   sağlayan mutex (karşılıklı dışlama / kritik bölge).
 *   - dolu_degil  : Tampon doluyken bekleyen üreticileri uyandırmak
 *                   için kullanılan koşul değişkeni.
 *   - bos_degil   : Tampon boşken bekleyen tüketicileri uyandırmak
 *                   için kullanılan koşul değişkeni.
 * --------------------------------------------------------------
 */
#ifndef BUFFER_H
#define BUFFER_H

#include <pthread.h>
#include <stdint.h>

#define TAMPON_AD_UZUNLUK 16

/* Tampon fonksiyonlarının dönüş kodları */
#define TAMPON_TAMAM      0   /* İşlem başarılı                          */
#define TAMPON_KAPANDI   -1   /* Program kapanıyor, işlem yapılmadı      */
#define TAMPON_HATA      -2   /* Geçersiz parametre veya bellek hatası  */

/* Sınırlı tampon yapısı */
typedef struct {
    char ad[TAMPON_AD_UZUNLUK];   /* Tamponun adı, örn. "A" veya "B"        */
    int *veri;                    /* Elemanların tutulduğu dairesel dizi    */
    int kapasite;                 /* En fazla kaç eleman tutulabileceği     */
    int sayi;                     /* Şu an tamponda kaç eleman olduğu       */
    int bas;                      /* Bir sonraki çıkarılacak elemanın yeri  */
    int son;                      /* Bir sonraki eklenecek elemanın yeri    */
    int kapaniyor;                /* 1 ise program kapanıyor demektir       */

    pthread_mutex_t kilit;        /* Kritik bölgeyi koruyan mutex           */
    pthread_cond_t dolu_degil;    /* "Tampon artık dolu değil" sinyali      */
    pthread_cond_t bos_degil;     /* "Tampon artık boş değil" sinyali       */
} Tampon;

/*
 * Tamponu hazırlar: belleği ayırır, mutex ve koşul değişkenlerini başlatır.
 * Başarılıysa TAMPON_TAMAM, değilse TAMPON_HATA döner.
 */
int tampon_olustur(Tampon *t, const char *ad, int kapasite);

/* Tamponun belleğini ve senkronizasyon nesnelerini serbest bırakır. */
void tampon_yok_et(Tampon *t);

/*
 * Tampona bir eleman ekler. Tampon doluysa yer açılana kadar bekler.
 *   thread_adi : Loglarda görünecek thread adı (örn. "P1")
 *   deger      : Eklenecek tamsayı
 *   bloke_ms   : NULL değilse, tampon dolu olduğu için beklenen süre
 *                (milisaniye) buraya yazılır. Performans ölçümünde kullanılır.
 * Dönüş: TAMPON_TAMAM ya da program kapanıyorsa TAMPON_KAPANDI.
 */
int tampon_ekle(Tampon *t, const char *thread_adi, int deger, double *bloke_ms);

/*
 * Tampondan bir eleman çıkarır (eleman tampondan silinir).
 * Tampon boşsa eleman gelene kadar bekler.
 *   deger    : Çıkarılan eleman buraya yazılır
 *   bloke_ms : NULL değilse, tampon boş olduğu için beklenen süre (ms)
 * Dönüş: TAMPON_TAMAM ya da program kapanıyorsa TAMPON_KAPANDI.
 */
int tampon_cikar(Tampon *t, const char *thread_adi, int *deger, double *bloke_ms);

/* Tampon doluysa 1, değilse 0 döner (kilit alınarak okunur). */
int tampon_dolu_mu(Tampon *t);

/* Tampon boşsa 1, değilse 0 döner (kilit alınarak okunur). */
int tampon_bos_mu(Tampon *t);

/* Tampondaki anlık eleman sayısını döner (kilit alınarak okunur). */
int tampon_eleman_sayisi(Tampon *t);

/*
 * Kapanış sinyali verir: bekleyen tüm üretici ve tüketicileri uyandırır.
 * Uyanan thread'ler TAMPON_KAPANDI alır ve döngülerinden çıkar.
 */
void tampon_kapat(Tampon *t);

/* tampon_aktar() fonksiyonunun ek dönüş kodu */
#define TAMPON_ZAMAN_ASIMI  -3  /* İkinci kilit beklenen sürede alınamadı (kilitlenme) */
#define TAMPON_TEKRAR_DENE  -4  /* Çıkış tamponu doluydu, aktarım yapılmadı   */

/*
 * KİLİTLENME MODU İÇİN (Deney 3):
 * Giriş tamponundan bir eleman alıp çıkış tamponuna aktarır; bunu yaparken
 * giriş tamponunun kilidini BIRAKMADAN çıkış tamponunun kilidini ister
 * ("tut ve bekle" - hold and wait).
 *
 * İki thread bunu zıt yönlerde yaparsa (biri A->B, diğeri B->A)
 * döngüsel bekleme oluşur ve kilitlenme (deadlock) meydana gelir:
 *   C3: A'yı tutuyor, B'yi bekliyor
 *   C4: B'yi tutuyor, A'yı bekliyor
 *
 * Programın sonsuza kadar donmaması için ikinci kilit en fazla
 * zaman_asimi_ms kadar beklenir. Süre dolarsa thread tuttuğu kilidi
 * bırakır (kurtarma) ve TAMPON_ZAMAN_ASIMI döner; çağıran taraf tekrar dener.
 *   deger    : Aktarılan eleman buraya yazılır
 *   bloke_ms : Beklenen toplam süre (ms), NULL olabilir
 */
int tampon_aktar(Tampon *giris, Tampon *cikis, const char *thread_adi,
                 int zaman_asimi_ms, int *deger, double *bloke_ms);

/* Tek bir tampon işleminde ayrıştırılmış bekleme ölçümleri (ns). */
typedef struct {
    uint64_t mutex_bekleme_ns;   /* Mutex edinmek için bloke olunan süre (ns)    */
    uint64_t kosul_bekleme_ns;   /* Koşul değişkeninde bloke olunan süre (ns)    */
    uint64_t toplam_bloke_ns;    /* mutex_bekleme_ns + kosul_bekleme_ns (net)    */
} TamponOlcum;

/* Ayrıntılı nanosaniye ölçümü döndüren tampon işlem arayüzleri. */
int tampon_ekle_olcumlu(Tampon *t, const char *thread_adi, int deger, TamponOlcum *olcum);
int tampon_cikar_olcumlu(Tampon *t, const char *thread_adi, int *deger, TamponOlcum *olcum);
int tampon_aktar_olcumlu(Tampon *giris, Tampon *cikis, const char *thread_adi,
                         int zaman_asimi_ms, int *deger, TamponOlcum *olcum);

#endif /* BUFFER_H */
