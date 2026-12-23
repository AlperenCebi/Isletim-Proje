/*
 * test_threads.c
 * --------------------------------------------------------------
 * Üretici/tüketici thread'lerinin testi (teslime dahil edilmesi gerekmez).
 *
 * Kişi 2'nin config okuyucusu (config_oku) hazır olmadığı için ayarlar
 * burada elle doldurulur. İki senaryo çalıştırılır:
 *
 *   Senaryo 1 - Ödevdeki örnek config (3 sn):
 *       A[22] B[12]  P1>A P2>A P3>B  A>C1  B>C2  B>C3>A
 *   Senaryo 2 - Kilitlenme modu, Deney 3'e benzer (3 sn):
 *       A[5] B[5]  P1,P2>A  P3,P4>B  A>C1  B>C2  A>C3>B  B>C4>A  A>C5
 *       (C3 ve C4 kilitleri zıt sırada ister)
 *
 * Her senaryoda tutarlılık kontrol edilir:
 *   üretilen (tüm thread'ler) = tüketilen (tüm thread'ler) + tamponlarda kalan
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "../src/thread_ortak.h"
#include "../src/common/utils.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

/* Bir thread ayarını kısaca doldurmak için yardımcı */
static void thread_ekle(Ayarlar *a, const char *ad, ThreadTuru tur,
                        int giris, int cikis, int sure_ms)
{
    ThreadAyari *t = &a->threadler[a->thread_sayisi++];
    snprintf(t->ad, sizeof(t->ad), "%s", ad);
    t->tur = tur;
    t->giris_tampon = giris;
    t->cikis_tampon = cikis;
    t->sure_ms = sure_ms;
}

/* Verilen ayarlarla sistemi çalıştırır; tutarlıysa 0 döner. */
static int senaryo_calistir(const char *baslik, Ayarlar *a, int sure_ms)
{
    Tampon tamponlar[MAKS_TAMPON];
    ThreadBaglam baglam[MAKS_THREAD];
    pthread_t idler[MAKS_THREAD];
    int calisiyor = 1;
    long uretilen = 0, tuketilen = 0, kilitlenme = 0, kalan = 0;
    int i;

    printf("\n=== %s ===\n", baslik);

    for (i = 0; i < a->tampon_sayisi; i++) {
        tampon_olustur(&tamponlar[i], a->tamponlar[i].ad, a->tamponlar[i].kapasite);
    }

    /* Her thread için bağlamı hazırla ve başlat. */
    for (i = 0; i < a->thread_sayisi; i++) {
        ThreadAyari *t = &a->threadler[i];
        memset(&baglam[i], 0, sizeof(baglam[i]));
        baglam[i].ayar = t;
        baglam[i].giris = (t->giris_tampon == TAMPON_YOK) ? NULL : &tamponlar[t->giris_tampon];
        baglam[i].cikis = (t->cikis_tampon == TAMPON_YOK) ? NULL : &tamponlar[t->cikis_tampon];
        baglam[i].kilitlenme_modu = a->kilitlenme_modu;
        baglam[i].calisiyor = &calisiyor;
        pthread_create(&idler[i], NULL,
                       t->tur == URETICI ? uretici_calis : tuketici_calis, &baglam[i]);
    }

    bekle_ms(sure_ms);

    /* Kapanış: bayrağı indir, tüm tamponları kapat, thread'leri bekle. */
    __atomic_store_n(&calisiyor, 0, __ATOMIC_SEQ_CST);
    for (i = 0; i < a->tampon_sayisi; i++) tampon_kapat(&tamponlar[i]);
    for (i = 0; i < a->thread_sayisi; i++) pthread_join(idler[i], NULL);

    for (i = 0; i < a->thread_sayisi; i++) {
        ThreadIstatistik *s = &baglam[i].ist;
        printf("%-3s uretti=%-5ld tuketti=%-5ld ort.bekleme=%6.2f ms  bloke=%7.1f ms  kilitlenme=%ld\n",
               a->threadler[i].ad, s->uretilen, s->tuketilen,
               s->bekleme_sayisi ? s->toplam_bekleme_ms / s->bekleme_sayisi : 0.0,
               s->toplam_bloke_ms, s->kilitlenme_sayisi);
        uretilen += s->uretilen;
        tuketilen += s->tuketilen;
        kilitlenme += s->kilitlenme_sayisi;
    }
    for (i = 0; i < a->tampon_sayisi; i++) {
        kalan += tamponlar[i].sayi;
        tampon_yok_et(&tamponlar[i]);
    }

    printf("Uretilen=%ld Tuketilen=%ld Kalan=%ld Kilitlenme=%ld -> %s\n",
           uretilen, tuketilen, kalan, kilitlenme,
           (uretilen == tuketilen + kalan) ? "TUTARLI" : "HATA: yaris durumu!");
    return (uretilen == tuketilen + kalan) ? 0 : 1;
}

int main(void)
{
    Ayarlar a;
    int hata = 0;

    zaman_baslat();
    log_ayarla(0);  /* Ayrıntılı log görmek için 1 yapın */

    /* Senaryo 1: ödevdeki örnek config */
    memset(&a, 0, sizeof(a));
    a.tampon_sayisi = 2;
    snprintf(a.tamponlar[0].ad, AD_UZUNLUK, "A"); a.tamponlar[0].kapasite = 22;
    snprintf(a.tamponlar[1].ad, AD_UZUNLUK, "B"); a.tamponlar[1].kapasite = 12;
    thread_ekle(&a, "P1", URETICI,  TAMPON_YOK, 0, 2);
    thread_ekle(&a, "P2", URETICI,  TAMPON_YOK, 0, 3);
    thread_ekle(&a, "P3", URETICI,  TAMPON_YOK, 1, 2);
    thread_ekle(&a, "C1", TUKETICI, 0, TAMPON_YOK, 2);
    thread_ekle(&a, "C2", TUKETICI, 1, TAMPON_YOK, 3);
    thread_ekle(&a, "C3", TUKETICI, 1, 0, 2);
    hata |= senaryo_calistir("Senaryo 1: odevdeki ornek config", &a, 3000);

    /* Senaryo 2: kilitlenme modu, C3 (A->B) ve C4 (B->A) zıt yönde */
    memset(&a, 0, sizeof(a));
    a.tampon_sayisi = 2;
    a.kilitlenme_modu = 1;
    snprintf(a.tamponlar[0].ad, AD_UZUNLUK, "A"); a.tamponlar[0].kapasite = 5;
    snprintf(a.tamponlar[1].ad, AD_UZUNLUK, "B"); a.tamponlar[1].kapasite = 5;
    thread_ekle(&a, "P1", URETICI,  TAMPON_YOK, 0, 10);
    thread_ekle(&a, "P2", URETICI,  TAMPON_YOK, 0, 10);
    thread_ekle(&a, "P3", URETICI,  TAMPON_YOK, 1, 10);
    thread_ekle(&a, "P4", URETICI,  TAMPON_YOK, 1, 10);
    thread_ekle(&a, "C1", TUKETICI, 0, TAMPON_YOK, 10);
    thread_ekle(&a, "C2", TUKETICI, 1, TAMPON_YOK, 10);
    thread_ekle(&a, "C3", TUKETICI, 0, 1, 10);   /* A'yi tutup B'yi ister */
    thread_ekle(&a, "C4", TUKETICI, 1, 0, 10);   /* B'yi tutup A'yi ister */
    thread_ekle(&a, "C5", TUKETICI, 0, TAMPON_YOK, 10);
    hata |= senaryo_calistir("Senaryo 2: kilitlenme modu", &a, 3000);

    return hata;
}
