/*
 * thread_ortak.h
 * --------------------------------------------------------------
 * Üretici ve tüketici iş parçacıklarının ortak tanımları.
 *
 * Her thread'e başlarken bir ThreadBaglam yapısı verilir. Bu yapıda:
 *   - thread'in ayarları (adı, süresi, hangi tampondan okuyup hangisine yazdığı)
 *   - kullanacağı tamponların adresleri
 *   - thread'in kendi ölçüm sayaçları (istatistik)
 * bulunur. Her thread YALNIZCA kendi sayaçlarını günceller; bu yüzden
 * sayaçlar için ayrıca kilit gerekmez. Program sonunda main() tüm
 * sayaçları toplayıp performans özetini çıkarır.
 * --------------------------------------------------------------
 */
#ifndef THREAD_ORTAK_H
#define THREAD_ORTAK_H

#include "buffer.h"
#include "config.h"

/* Kilitlenme modunda ikinci kilit için en fazla bekleme süresi (ms). */
#define KILIT_ZAMAN_ASIMI_MS  300

/* Bir thread'in performans ölçümleri */
typedef struct {
    long uretilen;              /* Tampona eklediği eleman sayısı                  */
    long tuketilen;             /* Tampondan aldığı eleman sayısı                  */
    double toplam_bekleme_ms;   /* Tampon işlemlerinde geçen toplam süre
                                   (kilit için sıra bekleme + bloke kalma)         */
    long bekleme_sayisi;        /* Kaç tampon işlemi ölçüldü (ortalama için)       */
    double toplam_bloke_ms;     /* Tampon dolu/boş olduğu için uyuduğu süre        */
    long kilitlenme_sayisi;     /* Kilitlenme modunda zaman aşımına uğrama sayısı  */
} ThreadIstatistik;

/* Thread'e başlangıçta verilen bilgiler */
typedef struct {
    const ThreadAyari *ayar;    /* Config'ten gelen ayarlar (ad, tür, süre)        */
    Tampon *giris;              /* Tükettiği tampon, yoksa NULL                    */
    Tampon *cikis;              /* Ürettiği tampon, yoksa NULL                     */
    int kilitlenme_modu;        /* 1 ise ara üretimde "tut ve bekle" kullanılır    */
    int *calisiyor;             /* 0 olunca thread döngüsünden çıkar               */
    ThreadIstatistik ist;       /* Bu thread'in sayaçları                          */
} ThreadBaglam;

/* Program hâlâ çalışıyor mu? (bayrak atomik olarak okunur) */
static inline int calismaya_devam(const ThreadBaglam *b)
{
    return __atomic_load_n(b->calisiyor, __ATOMIC_SEQ_CST);
}

/* pthread_create ile başlatılacak thread fonksiyonları.
 * arg parametresi bir ThreadBaglam* olmalıdır. */
void *uretici_calis(void *arg);   /* producer.c */
void *tuketici_calis(void *arg);  /* consumer.c */

#endif /* THREAD_ORTAK_H */
