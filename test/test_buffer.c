/*
 * test_buffer.c
 * --------------------------------------------------------------
 * Tampon modülünün tek başına testi (teslime dahil edilmesi gerekmez).
 *
 * 3 üretici ve 2 tüketici, kapasitesi 3 olan küçük bir tamponu
 * 2 saniye boyunca kullanır. Sonunda şunlar kontrol edilir:
 *   üretilen = tüketilen + tamponda kalan
 * Bu eşitlik bozulursa yarış durumu (race condition) var demektir.
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "../src/buffer.h"
#include "../src/common/utils.h"

#include <pthread.h>
#include <stdio.h>

static Tampon tampon;
static volatile int calisiyor = 1;

typedef struct {
    char ad[8];
    int sure_ms;
    long islem_sayisi;
    double toplam_bloke_ms;
} TestThread;

static void *uretici(void *arg)
{
    TestThread *th = arg;
    int deger = 0;
    double bloke;
    while (__atomic_load_n(&calisiyor, __ATOMIC_SEQ_CST)) {
        if (tampon_ekle(&tampon, th->ad, deger++, &bloke) != TAMPON_TAMAM) {
            break;
        }
        th->islem_sayisi++;
        th->toplam_bloke_ms += bloke;
        bekle_ms(th->sure_ms);
    }
    return NULL;
}

static void *tuketici(void *arg)
{
    TestThread *th = arg;
    int deger;
    double bloke;
    while (__atomic_load_n(&calisiyor, __ATOMIC_SEQ_CST)) {
        if (tampon_cikar(&tampon, th->ad, &deger, &bloke) != TAMPON_TAMAM) {
            break;
        }
        th->islem_sayisi++;
        th->toplam_bloke_ms += bloke;
        bekle_ms(th->sure_ms); /* hesaplamayı simüle et */
    }
    return NULL;
}

int main(void)
{
    TestThread u[3] = {{"P1", 2, 0, 0}, {"P2", 3, 0, 0}, {"P3", 2, 0, 0}};
    TestThread c[2] = {{"C1", 4, 0, 0}, {"C2", 5, 0, 0}};
    pthread_t tu[3], tc[2];
    long uretilen = 0, tuketilen = 0;
    int i, kalan;

    zaman_baslat();
    log_ayarla(0); /* 2 saniyede binlerce satır olmasın */

    if (tampon_olustur(&tampon, "A", 3) != TAMPON_TAMAM) {
        return 1;
    }

    for (i = 0; i < 3; i++) pthread_create(&tu[i], NULL, uretici, &u[i]);
    for (i = 0; i < 2; i++) pthread_create(&tc[i], NULL, tuketici, &c[i]);

    bekle_ms(2000);

    /* Kapanış: bayrağı indir, bekleyenleri uyandır, thread'leri topla. */
    __atomic_store_n(&calisiyor, 0, __ATOMIC_SEQ_CST);
    tampon_kapat(&tampon);
    for (i = 0; i < 3; i++) pthread_join(tu[i], NULL);
    for (i = 0; i < 2; i++) pthread_join(tc[i], NULL);

    for (i = 0; i < 3; i++) {
        uretilen += u[i].islem_sayisi;
        printf("%s: %ld uretti, toplam bloke %.1f ms\n", u[i].ad, u[i].islem_sayisi, u[i].toplam_bloke_ms);
    }
    for (i = 0; i < 2; i++) {
        tuketilen += c[i].islem_sayisi;
        printf("%s: %ld tuketti, toplam bloke %.1f ms\n", c[i].ad, c[i].islem_sayisi, c[i].toplam_bloke_ms);
    }
    kalan = tampon.sayi; /* tüm thread'ler bitti, kilitsiz okumak güvenli */

    printf("Uretilen=%ld Tuketilen=%ld Tamponda kalan=%d -> %s\n",
           uretilen, tuketilen, kalan,
           (uretilen == tuketilen + kalan) ? "TUTARLI" : "HATA: yaris durumu!");

    tampon_yok_et(&tampon);
    return (uretilen == tuketilen + kalan) ? 0 : 1;
}
