#define _POSIX_C_SOURCE 200809L

#include "deadlock.h"
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <stdio.h>

/* Ortak kaynak takip tablosu. */
static DeadlockDurum tablo;

/* Takip tablosunun kendisinde yarış durumunu engeller. */
static pthread_mutex_t tablo_kilidi =
    PTHREAD_MUTEX_INITIALIZER;

/* Monotonik saatten milisaniye cinsinden zaman alır. */
static uint64_t simdiki_zaman_ms(void)
{
    struct timespec zaman;

    clock_gettime(CLOCK_MONOTONIC, &zaman);

    return (uint64_t)zaman.tv_sec * 1000
         + (uint64_t)zaman.tv_nsec / 1000000;
}

/* Thread'in takip tablosundaki indeksini bulur. */
static int thread_bul(const char *ad)
{
    for (int i = 0; i < tablo.thread_sayisi; i++)
    {
        if (strcmp(tablo.threadler[i].ad, ad) == 0)
            return i;
    }

    return -1;
}

/* Kaynağın takip tablosundaki indeksini bulur. */
static int kaynak_bul(const char *ad)
{
    for (int i = 0; i < tablo.kaynak_sayisi; i++)
    {
        if (strcmp(tablo.kaynaklar[i].ad, ad) == 0)
            return i;
    }

    return -1;
}

/* Thread'in bekleme bilgilerini temizler. */
static void beklemeyi_temizle(int thread)
{
    tablo.threadler[thread].bekleme_turu = BEKLEMIYOR;
    tablo.threadler[thread].beklenen_kaynak = -1;
    tablo.threadler[thread].bekleme_baslangic_ms = 0;
}

/* Thread'ler başlatılmadan önce takip tablosunu hazırlar. */
int deadlock_hazirla(const Ayarlar *ayar)
{
    if (ayar == NULL ||
        ayar->thread_sayisi < 1 ||
        ayar->thread_sayisi > MAKS_THREAD ||
        ayar->tampon_sayisi < 1 ||
        ayar->tampon_sayisi > MAKS_TAMPON)
    {
        fprintf(stderr, "Gecersiz deadlock ayarlari.\n");
        return -1;
    }

    pthread_mutex_lock(&tablo_kilidi);

    memset(&tablo, 0, sizeof(tablo));

    tablo.thread_sayisi = ayar->thread_sayisi;
    tablo.kaynak_sayisi = ayar->tampon_sayisi;

    /* Başlangıçta hiçbir kaynağın sahibi yoktur. */
    for (int i = 0; i < tablo.kaynak_sayisi; i++)
    {
        strcpy(tablo.kaynaklar[i].ad,
               ayar->tamponlar[i].ad);

        tablo.kaynaklar[i].sahip = -1;
    }

    /* Başlangıçta hiçbir thread kaynak beklemiyor. */
    for (int i = 0; i < tablo.thread_sayisi; i++)
    {
        strcpy(tablo.threadler[i].ad,
               ayar->threadler[i].ad);

        beklemeyi_temizle(i);
    }

    pthread_mutex_unlock(&tablo_kilidi);

    return 0;
}

/* Thread'in bir mutex'i beklemeye başladığını kaydeder. */
void kaynak_bekliyor(const char *thread_adi,
                     const char *kaynak_adi)
{
    pthread_mutex_lock(&tablo_kilidi);

    int thread = thread_bul(thread_adi);
    int kaynak = kaynak_bul(kaynak_adi);

    if (thread != -1 && kaynak != -1)
    {
        tablo.threadler[thread].bekleme_turu =
            KILIT_BEKLIYOR;

        tablo.threadler[thread].beklenen_kaynak =
            kaynak;

        tablo.threadler[thread].bekleme_baslangic_ms =
            simdiki_zaman_ms();
    }

    pthread_mutex_unlock(&tablo_kilidi);
}

/* Kilidi alan thread'i kaynağın sahibi yapar. */
void kaynak_aldi(const char *thread_adi,
                 const char *kaynak_adi)
{
    pthread_mutex_lock(&tablo_kilidi);

    int thread = thread_bul(thread_adi);
    int kaynak = kaynak_bul(kaynak_adi);

    if (thread != -1 && kaynak != -1)
    {
        tablo.kaynaklar[kaynak].sahip = thread;

        beklemeyi_temizle(thread);
    }

    pthread_mutex_unlock(&tablo_kilidi);
}

/* Kaynağın sahiplik bilgisini kaldırır. */
void kaynak_birakti(const char *thread_adi,
                    const char *kaynak_adi)
{
    pthread_mutex_lock(&tablo_kilidi);

    int thread = thread_bul(thread_adi);
    int kaynak = kaynak_bul(kaynak_adi);

    if (thread != -1 && kaynak != -1)
    {
        if (tablo.kaynaklar[kaynak].sahip == thread)
            tablo.kaynaklar[kaynak].sahip = -1;
    }

    pthread_mutex_unlock(&tablo_kilidi);
}

/* Zaman aşımı nedeniyle sona eren kilit beklemesini temizler. */
void kaynak_vazgecti(const char *thread_adi,
                     const char *kaynak_adi)
{
    pthread_mutex_lock(&tablo_kilidi);

    int thread = thread_bul(thread_adi);
    int kaynak = kaynak_bul(kaynak_adi);

    if (thread != -1 && kaynak != -1)
    {
        if (tablo.threadler[thread].beklenen_kaynak ==
            kaynak &&
            tablo.threadler[thread].bekleme_turu ==
            KILIT_BEKLIYOR)
        {
            beklemeyi_temizle(thread);
        }
    }

    pthread_mutex_unlock(&tablo_kilidi);
}

/* Koşul değişkeninde bekleyen thread'i ayrı olarak takip eder. */
void kaynak_kosul_bekliyor(const char *thread_adi,
                           const char *kaynak_adi)
{
    pthread_mutex_lock(&tablo_kilidi);

    int thread = thread_bul(thread_adi);
    int kaynak = kaynak_bul(kaynak_adi);

    if (thread != -1 && kaynak != -1)
    {
        /* pthread_cond_wait sırasında mutex bırakılır. */
        if (tablo.kaynaklar[kaynak].sahip == thread)
            tablo.kaynaklar[kaynak].sahip = -1;

        tablo.threadler[thread].bekleme_turu =
            KOSUL_BEKLIYOR;

        tablo.threadler[thread].beklenen_kaynak =
            kaynak;

        tablo.threadler[thread].bekleme_baslangic_ms =
            simdiki_zaman_ms();
    }

    pthread_mutex_unlock(&tablo_kilidi);
}

/* İzleme sırasında kullanılacak tutarlı tablo kopyasını alır. */
void deadlock_anlik_durum(DeadlockDurum *durum)
{
    if (durum == NULL)
        return;

    pthread_mutex_lock(&tablo_kilidi);

    *durum = tablo;

    pthread_mutex_unlock(&tablo_kilidi);
}

/* ==========================================================
 * Bekleme grafiği (Wait-for Graph) ve DFS ile döngü tespiti
 * ========================================================== */

/*
 * Her thread için beklediği mutex'in sahibini belirler.
 * grafik[i] = j ise i numaralı thread, j numaralı thread'i bekler.
 * -1 değeri bekleme ilişkisi bulunmadığını gösterir.
 */
void deadlock_grafik_olustur(const DeadlockDurum *durum,
                            int grafik[MAKS_THREAD])
{
    for (int i = 0; i < MAKS_THREAD; i++)
        grafik[i] = -1;

    for (int i = 0; i < durum->thread_sayisi; i++)
    {
        const ThreadDurumu *thread = &durum->threadler[i];

        /*
         * Yalnızca mutex beklemeleri grafiğe eklenir.
         * Tamponun boş veya dolu olması nedeniyle bekleyen
         * thread'ler doğrudan deadlock olarak değerlendirilmez.
         */
        if (thread->bekleme_turu != KILIT_BEKLIYOR)
            continue;

        int kaynak = thread->beklenen_kaynak;

        if (kaynak < 0 || kaynak >= durum->kaynak_sayisi)
            continue;

        int sahip = durum->kaynaklar[kaynak].sahip;

        if (sahip >= 0 && sahip < durum->thread_sayisi)
            grafik[i] = sahip;
    }
}

/* DFS ile bekleme grafiğindeki döngüleri arar. */
static int dfs(int thread,
               const int grafik[MAKS_THREAD],
               int ziyaret[MAKS_THREAD],
               int dongu_id[MAKS_THREAD])
{
    /* Thread şu anda inceleniyor. */
    ziyaret[thread] = 1;

    int sonraki = grafik[thread];
    int dongu_sayisi = 0;

    if (sonraki != -1)
    {
        /* Daha önce ziyaret edilmemiş thread'e ilerle. */
        if (ziyaret[sonraki] == 0)
        {
            dongu_sayisi += dfs(sonraki, grafik,
                                ziyaret, dongu_id);
        }
        /* İncelenmekte olan thread'e tekrar ulaşıldı. */
        else if (ziyaret[sonraki] == 1)
        {
            /*
             * Döngünün kimliği olarak en küçük thread
             * indeksini kullanıyoruz.
             */
            int kimlik = sonraki;
            int mevcut = grafik[sonraki];

            while (mevcut != sonraki)
            {
                if (mevcut < kimlik)
                    kimlik = mevcut;

                mevcut = grafik[mevcut];
            }

            /* Yalnızca gerçek döngü üyelerini işaretle. */
            mevcut = sonraki;

            do
            {
                dongu_id[mevcut] = kimlik;
                mevcut = grafik[mevcut];

            } while (mevcut != sonraki);

            dongu_sayisi++;
        }
    }

    /* Thread'in incelenmesi tamamlandı. */
    ziyaret[thread] = 2;

    return dongu_sayisi;
}

/* Bekleme grafiğini oluşturur ve bütün döngüleri tespit eder. */
int deadlock_dongu_bul(const DeadlockDurum *durum,
                       int dongu_id[MAKS_THREAD])
{
    if (durum == NULL || dongu_id == NULL ||
        durum->thread_sayisi < 0 ||
        durum->thread_sayisi > MAKS_THREAD ||
        durum->kaynak_sayisi < 0 ||
        durum->kaynak_sayisi > MAKS_TAMPON)
        return -1;

    int grafik[MAKS_THREAD];
    int ziyaret[MAKS_THREAD] = {0};
    int dongu_sayisi = 0;

    /* Başlangıçta hiçbir thread döngü üyesi değildir. */
    for (int i = 0; i < MAKS_THREAD; i++)
        dongu_id[i] = -1;

    deadlock_grafik_olustur(durum, grafik);

    /* Ziyaret edilmemiş her thread için DFS çalıştır. */
    for (int i = 0; i < durum->thread_sayisi; i++)
    {
        if (ziyaret[i] == 0)
        {
            dongu_sayisi += dfs(i, grafik,
                                ziyaret, dongu_id);
        }
    }

    return dongu_sayisi;
}