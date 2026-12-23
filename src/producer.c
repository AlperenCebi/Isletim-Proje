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

#include <stddef.h>

void *uretici_calis(void *arg)
{
    ThreadBaglam *b = (ThreadBaglam *)arg;
    const char *ad = b->ayar->ad;
    int sonraki_deger = 1;   /* Üretilen tamsayılar 1, 2, 3, ... şeklinde artar */
    double bloke_ms, islem_basi;

    log_yaz("%s baslatildi (uretici, %s tamponuna her %d ms'de bir)",
            ad, b->cikis->ad, b->ayar->sure_ms);

    while (calismaya_devam(b)) {
        /* Tampona ekle ve bu işlemin ne kadar sürdüğünü ölç. */
        islem_basi = zaman_ms();
        if (tampon_ekle(b->cikis, ad, sonraki_deger, &bloke_ms) != TAMPON_TAMAM) {
            break;  /* Tampon kapandı: program sona eriyor */
        }
        b->ist.toplam_bekleme_ms += zaman_ms() - islem_basi;
        b->ist.bekleme_sayisi++;
        b->ist.toplam_bloke_ms += bloke_ms;
        b->ist.uretilen++;
        sonraki_deger++;

        /* Üretim aralığı kadar bekle. */
        bekle_ms(b->ayar->sure_ms);
    }

    log_yaz("%s sonlandi (%ld eleman uretti)", ad, b->ist.uretilen);
    return NULL;
}
