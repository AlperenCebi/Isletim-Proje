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
    TamponOlcum olcum;
    uint64_t islem_basi, islem_sonu, uyku_basi, uyku_sonu;
    int sonuc;

    log_yaz(ad, "%s baslatildi (uretici, %s tamponuna her %d ms'de bir)",
            ad, b->cikis->ad, b->ayar->sure_ms);

    while (calismaya_devam(b)) {
        /* Tampona ekle ve toplam işlem süresi ile gerçek bloke süresini ayrı ölç. */
        islem_basi = zaman_ns();
        sonuc = tampon_ekle_olcumlu(b->cikis, ad, sonraki_deger, &olcum);
        islem_sonu = zaman_ns();

        if (islem_basi != UINT64_MAX && islem_sonu != UINT64_MAX &&
            islem_sonu >= islem_basi) {
            uint64_t islem_ns = islem_sonu - islem_basi;
            uint64_t bloke_ns = olcum.toplam_bloke_ns;
            if (bloke_ns > islem_ns) {
                islem_ns = bloke_ns;
            }
            metrics_islem_bekleme(&b->metrik, islem_ns, bloke_ns);
            b->ist.toplam_bekleme_ms += (double)islem_ns / 1e6;
            b->ist.bekleme_sayisi++;
            b->ist.toplam_bloke_ms += (double)bloke_ns / 1e6;
            b->ist.mutex_bekleme_ns += olcum.mutex_bekleme_ns;
            b->ist.kosul_bekleme_ns += olcum.kosul_bekleme_ns;
        }

        if (sonuc != TAMPON_TAMAM) {
            break;  /* Tampon kapandı: program sona eriyor */
        }

        b->metrik.ilk_uretim++;
        b->ist.uretilen++;
        sonraki_deger = (sonraki_deger == INT_MAX) ? 1 : (sonraki_deger + 1);

        /* Üretim aralığı (hesaplama/uyku) bloke süresinden ayrı ölçülür. */
        uyku_basi = zaman_ns();
        kesilebilir_bekle_ms(b, b->ayar->sure_ms);
        uyku_sonu = zaman_ns();
        if (uyku_basi != UINT64_MAX && uyku_sonu != UINT64_MAX &&
            uyku_sonu >= uyku_basi) {
            b->ist.hesaplama_uyku_ns += uyku_sonu - uyku_basi;
        }
    }

    log_yaz(ad, "%s sonlandi (%ld eleman uretti)", ad, b->ist.uretilen);
    return NULL;
}
