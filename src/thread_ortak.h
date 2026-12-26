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
#include "metrics.h"
#include "common/utils.h"

/* Kilitlenme modunda ikinci kilit için en fazla bekleme süresi (ms). */
#define KILIT_ZAMAN_ASIMI_MS  300

/* Bir thread'in performans ölçümleri */
typedef struct {
    long uretilen;              /* Tampona eklediği eleman sayısı                  */
    long tuketilen;             /* Tampondan aldığı eleman sayısı                  */
    double toplam_bekleme_ms;   /* Tampon işlemlerinde geçen toplam süre           */
    long bekleme_sayisi;        /* Kaç tampon işlemi ölçüldü (ortalama paydası)    */
    double toplam_bloke_ms;     /* Gerçek bloke süresi (mutex + koşul, ms)         */
    long kilitlenme_sayisi;     /* Kilitlenme modunda zaman aşımına uğrama sayısı  */
    uint64_t mutex_bekleme_ns;  /* Yalnızca mutex edinme beklemeleri toplamı (ns)  */
    uint64_t kosul_bekleme_ns;  /* Yalnızca koşul değişkeni beklemeleri (ns)       */
    uint64_t hesaplama_uyku_ns; /* Simülasyon/hesaplama uykusu süresi (ns)         */
} ThreadIstatistik;

/* Thread'e başlangıçta verilen bilgiler */
typedef struct {
    const ThreadAyari *ayar;    /* Config'ten gelen ayarlar (ad, tür, süre)        */
    Tampon *giris;              /* Tükettiği tampon, yoksa NULL                    */
    Tampon *cikis;              /* Ürettiği tampon, yoksa NULL                     */
    int kilitlenme_modu;        /* 1 ise ara üretimde "tut ve bekle" kullanılır    */
    int *calisiyor;             /* 0 olunca thread döngüsünden çıkar               */
    ThreadIstatistik ist;       /* Bu thread'in sayaçları (eski test uyumluluğu)   */
    thread_metrics_t metrik;    /* Kişi 3 performans metrikleri                    */
} ThreadBaglam;

/* Program hâlâ çalışıyor mu? (bayrak atomik olarak okunur) */
static inline int calismaya_devam(const ThreadBaglam *b)
{
    return __atomic_load_n(b->calisiyor, __ATOMIC_SEQ_CST);
}

/* Uzun uykularda kapanışa hızlı yanıt verebilen kesilebilir bekleme. */
static inline void kesilebilir_bekle_ms(const ThreadBaglam *b, int sure_ms)
{
    if (sure_ms <= 0) {
        return;
    }
    if (sure_ms <= 50) {
        if (calismaya_devam(b)) {
            bekle_ms((uint64_t)sure_ms);
        }
        return;
    }
    uint64_t bas = zaman_ns();
    uint64_t hedef_ns = (uint64_t)sure_ms * UINT64_C(1000000);
    while (calismaya_devam(b)) {
        uint64_t simdi = zaman_ns();
        if (bas == UINT64_MAX || simdi == UINT64_MAX) {
            bekle_ms((uint64_t)sure_ms);
            return;
        }
        uint64_t gecen = (simdi >= bas) ? (simdi - bas) : 0;
        if (gecen >= hedef_ns) {
            break;
        }
        uint64_t kalan_ms = (hedef_ns - gecen + UINT64_C(999999)) / UINT64_C(1000000);
        bekle_ms(kalan_ms > 50 ? 50 : kalan_ms);
    }
}

/* pthread_create ile başlatılacak thread fonksiyonları.
 * arg parametresi bir ThreadBaglam* olmalıdır. */
void *uretici_calis(void *arg);   /* producer.c */
void *tuketici_calis(void *arg);  /* consumer.c */

#endif /* THREAD_ORTAK_H */
