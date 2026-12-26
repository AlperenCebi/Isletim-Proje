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

/* Tüketilen elemanı "işleyip" yeni bir değer üretir (döngülü aktarımda taşmasız). */
static int elemani_isle(int deger)
{
    unsigned int u = (unsigned int)deger;
    u = (u * 2u) & 0x7FFFFFFFu;
    return (int)u;
}

/* Tek bir tampon işleminin toplam süresini ve gerçek bloke süresini çift saymadan kaydeder. */
static void bekleme_kaydet(ThreadBaglam *b, uint64_t bas_ns, uint64_t son_ns,
                           const TamponOlcum *olcum)
{
    if (bas_ns != UINT64_MAX && son_ns != UINT64_MAX && son_ns >= bas_ns) {
        uint64_t islem_ns = son_ns - bas_ns;
        uint64_t bloke_ns = olcum ? olcum->toplam_bloke_ns : 0;
        if (bloke_ns > islem_ns) {
            islem_ns = bloke_ns;
        }
        metrics_islem_bekleme(&b->metrik, islem_ns, bloke_ns);
        b->ist.toplam_bekleme_ms += (double)islem_ns / 1e6;
        b->ist.bekleme_sayisi++;
        b->ist.toplam_bloke_ms += (double)bloke_ns / 1e6;
        if (olcum != NULL) {
            b->ist.mutex_bekleme_ns += olcum->mutex_bekleme_ns;
            b->ist.kosul_bekleme_ns += olcum->kosul_bekleme_ns;
        }
    }
}

/* Normal mod: girişten al, ayrıca (varsa) çıkışa ekle. */
static int normal_adim(ThreadBaglam *b)
{
    const char *ad = b->ayar->ad;
    int deger, sonuc;
    TamponOlcum olcum;
    uint64_t islem_basi, islem_sonu;

    /* 1) Giriş tamponundan eleman al (kapanışta kesilen bekleme dahil). */
    islem_basi = zaman_ns();
    sonuc = tampon_cikar_olcumlu(b->giris, ad, &deger, &olcum);
    islem_sonu = zaman_ns();
    bekleme_kaydet(b, islem_basi, islem_sonu, &olcum);
    if (sonuc != TAMPON_TAMAM) {
        return 0;  /* kapanış */
    }

    b->ist.tuketilen++;
    if (b->cikis != NULL) {
        b->metrik.ara_tuketim++;
    } else {
        b->metrik.nihai_tuketim++;
    }

    /* 2) Ara üretim varsa: işle ve çıkış tamponuna ekle. */
    if (b->cikis != NULL) {
        islem_basi = zaman_ns();
        sonuc = tampon_ekle_olcumlu(b->cikis, ad, elemani_isle(deger), &olcum);
        islem_sonu = zaman_ns();
        bekleme_kaydet(b, islem_basi, islem_sonu, &olcum);
        if (sonuc != TAMPON_TAMAM) {
            return 0;  /* kapanış (yarım aktarım: ara_tuketim > ara_uretim) */
        }
        b->metrik.ara_uretim++;
        b->ist.uretilen++;
    }
    return 1;
}

/* Kilitlenme modu: iki kilidi iç içe alarak aktar. */
static int kilitlenme_modu_adim(ThreadBaglam *b)
{
    const char *ad = b->ayar->ad;
    int deger, sonuc;
    TamponOlcum olcum;
    uint64_t islem_basi, islem_sonu;

    islem_basi = zaman_ns();
    sonuc = tampon_aktar_olcumlu(b->giris, b->cikis, ad, KILIT_ZAMAN_ASIMI_MS,
                                 &deger, &olcum);
    islem_sonu = zaman_ns();
    bekleme_kaydet(b, islem_basi, islem_sonu, &olcum);

    switch (sonuc) {
    case TAMPON_TAMAM:
        b->metrik.ara_tuketim++;
        b->metrik.ara_uretim++;
        b->ist.tuketilen++;
        b->ist.uretilen++;
        return 1;
    case TAMPON_ZAMAN_ASIMI:
        /* Kilitlenme yaşandı ve kurtarıldı; sayacı artır ve tekrar dene. */
        b->ist.kilitlenme_sayisi++;
        return 1;
    case TAMPON_TEKRAR_DENE:
        /* Çıkış tamponu doluydu; kısa bir süre bekleyip tekrar dene. */
        kesilebilir_bekle_ms(b, 1);
        return 1;
    default:
        return 0;  /* TAMPON_KAPANDI veya TAMPON_HATA: program bitiyor */
    }
}

void *tuketici_calis(void *arg)
{
    ThreadBaglam *b = (ThreadBaglam *)arg;
    const char *ad = b->ayar->ad;
    int ara_uretim = (b->cikis != NULL);
    uint64_t uyku_basi, uyku_sonu;

    if (ara_uretim) {
        log_yaz(ad, "%s baslatildi (tuketici, %s -> %s, %d ms%s)", ad, b->giris->ad,
                b->cikis->ad, b->ayar->sure_ms,
                b->kilitlenme_modu ? ", kilitlenme modu" : "");
    } else {
        log_yaz(ad, "%s baslatildi (tuketici, %s tamponundan, %d ms)",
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
        /* Hesaplamayı simüle eden uyku süresi bloke süresinden ayrı ölçülür. */
        uyku_basi = zaman_ns();
        kesilebilir_bekle_ms(b, b->ayar->sure_ms);
        uyku_sonu = zaman_ns();
        if (uyku_basi != UINT64_MAX && uyku_sonu != UINT64_MAX &&
            uyku_sonu >= uyku_basi) {
            b->ist.hesaplama_uyku_ns += uyku_sonu - uyku_basi;
        }
    }

    log_yaz(ad, "%s sonlandi (%ld tuketti, %ld uretti, %ld kilitlenme)",
            ad, b->ist.tuketilen, b->ist.uretilen, b->ist.kilitlenme_sayisi);
    return NULL;
}
