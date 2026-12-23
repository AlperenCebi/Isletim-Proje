/*
 * consumer.c
 * --------------------------------------------------------------
 * Tüketici (consumer) iş parçacığı.
 *
 * Config'e göre üç şekilde çalışabilir:
 *
 *   1) Sadece tüketici ("A>C1"):
 *        A'dan bir eleman alır (eleman tampondan silinir), sonra sure_ms
 *        kadar uyuyarak hesaplama yapıyormuş gibi davranır.
 *
 *   2) Ara üretim yapan tüketici ("B>C3>A"), normal mod:
 *        B'den alır, kilidi bırakır, sonra elemanı işleyip A'ya ekler.
 *        İki kilit aynı anda tutulmadığı için kilitlenme olmaz.
 *
 *   3) Ara üretim yapan tüketici, kilitlenme modu ("deadlock:1"):
 *        B'nin kilidini tutarken A'nın kilidini ister (tut ve bekle).
 *        Zıt yönde aktarım yapan başka bir thread varsa kilitlenme oluşur.
 *        Zaman aşımında tuttuğu kilidi bırakıp tekrar dener.
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "thread_ortak.h"
#include "common/utils.h"

#include <stddef.h>

/* Tüketilen elemanı "işleyip" yeni bir değer üretir (basit bir hesap). */
static int elemani_isle(int deger)
{
    return deger * 2;
}

/* Normal mod: girişten al, ayrıca (varsa) çıkışa ekle. */
static int normal_adim(ThreadBaglam *b)
{
    const char *ad = b->ayar->ad;
    int deger;
    double bloke_ms, islem_basi;

    /* 1) Giriş tamponundan eleman al. */
    islem_basi = zaman_ms();
    if (tampon_cikar(b->giris, ad, &deger, &bloke_ms) != TAMPON_TAMAM) {
        return 0;  /* kapanış */
    }
    b->ist.toplam_bekleme_ms += zaman_ms() - islem_basi;
    b->ist.bekleme_sayisi++;
    b->ist.toplam_bloke_ms += bloke_ms;
    b->ist.tuketilen++;

    /* 2) Ara üretim varsa: işle ve çıkış tamponuna ekle. */
    if (b->cikis != NULL) {
        islem_basi = zaman_ms();
        if (tampon_ekle(b->cikis, ad, elemani_isle(deger), &bloke_ms) != TAMPON_TAMAM) {
            return 0;  /* kapanış */
        }
        b->ist.toplam_bekleme_ms += zaman_ms() - islem_basi;
        b->ist.bekleme_sayisi++;
        b->ist.toplam_bloke_ms += bloke_ms;
        b->ist.uretilen++;
    }
    return 1;
}

/* Kilitlenme modu: iki kilidi iç içe alarak aktar. */
static int kilitlenme_modu_adim(ThreadBaglam *b)
{
    const char *ad = b->ayar->ad;
    int deger, sonuc;
    double bloke_ms, islem_basi;

    islem_basi = zaman_ms();
    sonuc = tampon_aktar(b->giris, b->cikis, ad, KILIT_ZAMAN_ASIMI_MS, &deger, &bloke_ms);
    b->ist.toplam_bekleme_ms += zaman_ms() - islem_basi;
    b->ist.bekleme_sayisi++;
    b->ist.toplam_bloke_ms += bloke_ms;

    switch (sonuc) {
    case TAMPON_TAMAM:
        b->ist.tuketilen++;
        b->ist.uretilen++;
        return 1;
    case TAMPON_ZAMAN_ASIMI:
        /* Kilitlenme yaşandı ve kurtarıldı; sayacı artır ve tekrar dene. */
        b->ist.kilitlenme_sayisi++;
        return 1;
    case TAMPON_TEKRAR_DENE:
        /* Çıkış tamponu doluydu; kısa bir süre bekleyip tekrar dene. */
        bekle_ms(1);
        return 1;
    default:
        return 0;  /* TAMPON_KAPANDI: program bitiyor */
    }
}

void *tuketici_calis(void *arg)
{
    ThreadBaglam *b = (ThreadBaglam *)arg;
    const char *ad = b->ayar->ad;
    int ara_uretim = (b->cikis != NULL);

    if (ara_uretim) {
        log_yaz("%s baslatildi (tuketici, %s -> %s, %d ms%s)", ad, b->giris->ad,
                b->cikis->ad, b->ayar->sure_ms,
                b->kilitlenme_modu ? ", kilitlenme modu" : "");
    } else {
        log_yaz("%s baslatildi (tuketici, %s tamponundan, %d ms)",
                ad, b->giris->ad, b->ayar->sure_ms);
    }

    while (calismaya_devam(b)) {
        int devam;
        if (ara_uretim && b->kilitlenme_modu) {
            devam = kilitlenme_modu_adim(b);
        } else {
            devam = normal_adim(b);
        }
        if (!devam) {
            break;
        }
        /* Hesaplamayı simüle etmek için bekle. */
        bekle_ms(b->ayar->sure_ms);
    }

    log_yaz("%s sonlandi (%ld tuketti, %ld uretti, %ld kilitlenme)",
            ad, b->ist.tuketilen, b->ist.uretilen, b->ist.kilitlenme_sayisi);
    return NULL;
}
