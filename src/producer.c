/*
 * producer.c
 * --------------------------------------------------------------
 * Üretici (producer) iş parçacığı.
 *
 * Config'teki "P1>A" ve "P1:2" satırlarına göre çalışır:
 *   - Her döngüde bir tamsayı üretip çıkış tamponuna (A) ekler.
 *   - Tampon doluysa tampon_ekle() içinde yer açılana kadar bekler.
 *   - Ekledikten sonra sure_ms kadar uyur (üretim aralığı).
 * Program kapanırken (calisiyor = 0) döngüden çıkar.
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "thread_ortak.h"
#include "common/utils.h"

#include <limits.h>
#include <stddef.h>

void *uretici_calis(void *arg)
{
    ThreadBaglam *b = (ThreadBaglam *)arg;
    const char *ad = b->ayar->ad;
    int sonraki_deger = 1;   /* Üretilen tamsayılar 1, 2, 3, ... şeklinde artar */
    double bloke_ms;
    uint64_t islem_basi, islem_sonu;
    int sonuc;

    log_yaz(ad, "%s baslatildi (uretici, %s tamponuna her %d ms'de bir)",
            ad, b->cikis->ad, b->ayar->sure_ms);

    while (calismaya_devam(b)) {
        /* Tampona ekle ve bu işlemin ne kadar sürdüğünü ölç (kapanışta kesilse de). */
        islem_basi = zaman_ns();
        sonuc = tampon_ekle(b->cikis, ad, sonraki_deger, &bloke_ms);
        islem_sonu = zaman_ns();

        if (islem_basi != UINT64_MAX && islem_sonu != UINT64_MAX &&
            islem_sonu >= islem_basi) {
            metrics_bekleme(&b->metrik, islem_basi, islem_sonu, bloke_ms > 0.0);
            b->ist.toplam_bekleme_ms += (double)(islem_sonu - islem_basi) / 1e6;
            b->ist.bekleme_sayisi++;
            b->ist.toplam_bloke_ms += bloke_ms;
        }

        if (sonuc != TAMPON_TAMAM) {
            break;  /* Tampon kapandı: program sona eriyor */
        }

        b->metrik.ilk_uretim++;
        b->ist.uretilen++;
        sonraki_deger = (sonraki_deger == INT_MAX) ? 1 : (sonraki_deger + 1);

        /* Üretim aralığı kadar bekle (kapanışta kesilebilir). */
        kesilebilir_bekle_ms(b, b->ayar->sure_ms);
    }

    log_yaz(ad, "%s sonlandi (%ld eleman uretti)", ad, b->ist.uretilen);
    return NULL;
}
