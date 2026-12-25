#define _POSIX_C_SOURCE 200809L

#include "../src/buffer.h"
#include "../src/config.h"
#include "../src/deadlock.h"
#include "../src/deadlock_monitor.h"
#include "../src/common/utils.h"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static void test_wfg_ve_dfs_birim(void)
{
    DeadlockDurum d;
    int dongu_id[MAKS_THREAD];

    /* 1) 2-thread dongusu: C3 -> C4 -> C3 */
    memset(&d, 0, sizeof(d));
    d.thread_sayisi = 3;
    d.kaynak_sayisi = 2;
    strcpy(d.threadler[0].ad, "P1");
    strcpy(d.threadler[1].ad, "C3");
    strcpy(d.threadler[2].ad, "C4");
    strcpy(d.kaynaklar[0].ad, "A");
    strcpy(d.kaynaklar[1].ad, "B");

    d.kaynaklar[0].sahip = 1; /* C3 holds A */
    d.kaynaklar[1].sahip = 2; /* C4 holds B */
    d.threadler[0].bekleme_turu = BEKLEMIYOR;
    d.threadler[0].beklenen_kaynak = -1;
    d.threadler[1].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[1].beklenen_kaynak = 1; /* C3 waits B */
    d.threadler[1].bekleme_baslangic_ms = 100;
    d.threadler[2].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[2].beklenen_kaynak = 0; /* C4 waits A */
    d.threadler[2].bekleme_baslangic_ms = 101;

    assert(deadlock_dongu_bul(&d, dongu_id) == 1);
    assert(dongu_id[0] == -1);
    assert(dongu_id[1] == 1 && dongu_id[2] == 1);

    /* 2) Kosul beklemesi (KOSUL_BEKLIYOR) deadlock sayilmamali */
    d.threadler[2].bekleme_turu = KOSUL_BEKLIYOR;
    assert(deadlock_dongu_bul(&d, dongu_id) == 0);
    assert(dongu_id[1] == -1 && dongu_id[2] == -1);

    /* 3) 3-thread dongusu: T0 -> T1 -> T2 -> T0 */
    memset(&d, 0, sizeof(d));
    d.thread_sayisi = 3;
    d.kaynak_sayisi = 3;
    for (int i = 0; i < 3; i++) {
        snprintf(d.threadler[i].ad, AD_UZUNLUK, "C%d", i + 1);
        snprintf(d.kaynaklar[i].ad, AD_UZUNLUK, "R%d", i);
        d.kaynaklar[i].sahip = i;
        d.threadler[i].bekleme_turu = KILIT_BEKLIYOR;
        d.threadler[i].beklenen_kaynak = (i + 1) % 3;
        d.threadler[i].bekleme_baslangic_ms = 200 + (uint64_t)i;
    }
    assert(deadlock_dongu_bul(&d, dongu_id) == 1);
    assert(dongu_id[0] == 0 && dongu_id[1] == 0 && dongu_id[2] == 0);

    /* 4) Iki ayrik dongu -> 2 */
    memset(&d, 0, sizeof(d));
    d.thread_sayisi = 4;
    d.kaynak_sayisi = 4;
    for (int i = 0; i < 4; i++) {
        snprintf(d.threadler[i].ad, AD_UZUNLUK, "C%d", i + 1);
        snprintf(d.kaynaklar[i].ad, AD_UZUNLUK, "R%d", i);
        d.kaynaklar[i].sahip = i;
        d.threadler[i].bekleme_turu = KILIT_BEKLIYOR;
        d.threadler[i].bekleme_baslangic_ms = 300;
    }
    d.threadler[0].beklenen_kaynak = 1;
    d.threadler[1].beklenen_kaynak = 0;
    d.threadler[2].beklenen_kaynak = 3;
    d.threadler[3].beklenen_kaynak = 2;
    assert(deadlock_dongu_bul(&d, dongu_id) == 2);
    assert(dongu_id[0] == 0 && dongu_id[1] == 0);
    assert(dongu_id[2] == 2 && dongu_id[3] == 2);

    puts("PASS: WFG ve Hakan DFS dongu tespit birim testleri");
}

static void test_izleyici_mukerrer_ve_hata(void)
{
    DeadlockDurum d;
    memset(&d, 0, sizeof(d));
    d.thread_sayisi = 2;
    d.kaynak_sayisi = 2;
    strcpy(d.threadler[0].ad, "C3");
    strcpy(d.threadler[1].ad, "C4");
    strcpy(d.kaynaklar[0].ad, "A");
    strcpy(d.kaynaklar[1].ad, "B");
    d.kaynaklar[0].sahip = 0;
    d.kaynaklar[1].sahip = 1;
    d.threadler[0].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[0].beklenen_kaynak = 1;
    d.threadler[0].bekleme_baslangic_ms = 500;
    d.threadler[1].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[1].beklenen_kaynak = 0;
    d.threadler[1].bekleme_baslangic_ms = 501;

    deadlock_izleyici_sifirla();
    /* Baslatilmamis/taranmamis izleyici sessizce 0 donmemeli */
    assert(tespit_edilen_kilitlenme_sayisi() == -1);
    assert(deadlock_izleyici_hata_kodu() != 0);

    /* Ayni dongu 10 kez taranir -> yalnizca 1 kez sayilmali */
    assert(deadlock_izleyici_tara_durum(&d) == 1);
    for (int i = 0; i < 9; i++) {
        assert(deadlock_izleyici_tara_durum(&d) == 0);
    }
    assert(tespit_edilen_kilitlenme_sayisi() == 1);
    assert(deadlock_izleyici_hata_kodu() == 0);

    /* Dongu cozuldu */
    d.threadler[0].bekleme_turu = BEKLEMIYOR;
    d.threadler[0].beklenen_kaynak = -1;
    assert(deadlock_izleyici_tara_durum(&d) == 0);

    /* Dongu yeniden olustu -> 2. olay */
    d.threadler[0].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[0].beklenen_kaynak = 1;
    d.threadler[0].bekleme_baslangic_ms = 900;
    d.threadler[1].bekleme_baslangic_ms = 901;
    assert(deadlock_izleyici_tara_durum(&d) == 1);
    assert(tespit_edilen_kilitlenme_sayisi() == 2);

    /* Bos tarama olmadan yeni zaman damgali yeni dongu -> 3. olay */
    d.threadler[0].bekleme_baslangic_ms = 1300;
    d.threadler[1].bekleme_baslangic_ms = 1301;
    assert(deadlock_izleyici_tara_durum(&d) == 1);
    assert(tespit_edilen_kilitlenme_sayisi() == 3);

    /* Hata durumu: NULL durum -> sessizce 0 raporlamamali, -1 donmeli */
    assert(deadlock_izleyici_tara_durum(NULL) == -1);
    assert(tespit_edilen_kilitlenme_sayisi() == -1);
    assert(deadlock_izleyici_hata_kodu() != 0);

    deadlock_izleyici_sifirla();
    puts("PASS: izleyici mukerrer engelleme ve hata raporlama testleri");
}

typedef struct {
    const char *ad;
    Tampon *ilk;
    Tampon *ikinci;
    pthread_barrier_t *bariyer;
    int zaman_asimi_ms;
    int zaman_asimi_oldu;
} DeterministikArg;

static void *deterministik_kilitlenme_thread(void *arg)
{
    DeterministikArg *a = (DeterministikArg *)arg;
    struct timespec son_an;

    /* 1) Ilk kilidi al ve bariyerde karsi thread'i bekle (garantili tut-ve-bekle). */
    kaynak_bekliyor(a->ad, a->ilk->ad);
    pthread_mutex_lock(&a->ilk->kilit);
    kaynak_aldi(a->ad, a->ilk->ad);

    pthread_barrier_wait(a->bariyer);

    /* 2) Ilk kilit eldeyken ikinci kilidi sureli iste -> gercek WFG dongusu. */
    clock_gettime(CLOCK_REALTIME, &son_an);
    son_an.tv_sec += a->zaman_asimi_ms / 1000;
    son_an.tv_nsec += (long)(a->zaman_asimi_ms % 1000) * 1000000L;
    if (son_an.tv_nsec >= 1000000000L) {
        son_an.tv_sec += 1;
        son_an.tv_nsec -= 1000000000L;
    }

    kaynak_bekliyor(a->ad, a->ikinci->ad);
    int rc = pthread_mutex_timedlock(&a->ikinci->kilit, &son_an);
    if (rc == 0) {
        kaynak_aldi(a->ad, a->ikinci->ad);
        kaynak_birakti(a->ad, a->ikinci->ad);
        pthread_mutex_unlock(&a->ikinci->kilit);
    } else {
        kaynak_vazgecti(a->ad, a->ikinci->ad);
        a->zaman_asimi_oldu = 1;
    }

    kaynak_birakti(a->ad, a->ilk->ad);
    pthread_mutex_unlock(&a->ilk->kilit);
    return NULL;
}

typedef struct {
    const char *ad;
    Tampon *tampon;
    pthread_barrier_t *bariyer;
    int tutma_ms;
} SadeceTutArg;

static void *sadece_kilit_tut_thread(void *arg)
{
    SadeceTutArg *a = (SadeceTutArg *)arg;
    kaynak_bekliyor(a->ad, a->tampon->ad);
    pthread_mutex_lock(&a->tampon->kilit);
    kaynak_aldi(a->ad, a->tampon->ad);

    pthread_barrier_wait(a->bariyer);
    bekle_ms((uint64_t)a->tutma_ms);

    kaynak_birakti(a->ad, a->tampon->ad);
    pthread_mutex_unlock(&a->tampon->kilit);
    return NULL;
}

static void test_deterministik_canli_deadlock(void)
{
    Ayarlar ayar;
    memset(&ayar, 0, sizeof(ayar));
    ayar.tampon_sayisi = 2;
    strcpy(ayar.tamponlar[0].ad, "A");
    ayar.tamponlar[0].kapasite = 2;
    strcpy(ayar.tamponlar[1].ad, "B");
    ayar.tamponlar[1].kapasite = 2;
    ayar.thread_sayisi = 2;
    strcpy(ayar.threadler[0].ad, "C3");
    strcpy(ayar.threadler[1].ad, "C4");

    Tampon A, B;
    assert(tampon_olustur(&A, "A", 2) == TAMPON_TAMAM);
    assert(tampon_olustur(&B, "B", 2) == TAMPON_TAMAM);

    /* Senaryo A: Gercek karsilikli deadlock -> izleyici tam 1 kez tespit etmeli */
    assert(deadlock_hazirla(&ayar) == 0);
    deadlock_izleyici_sifirla();
    kilitlenme_izleyici_baslat();

    pthread_barrier_t bariyer;
    assert(pthread_barrier_init(&bariyer, NULL, 2) == 0);

    DeterministikArg arg1 = {"C3", &A, &B, &bariyer, 250, 0};
    DeterministikArg arg2 = {"C4", &B, &A, &bariyer, 250, 0};
    pthread_t t1, t2;
    assert(pthread_create(&t1, NULL, deterministik_kilitlenme_thread, &arg1) == 0);
    assert(pthread_create(&t2, NULL, deterministik_kilitlenme_thread, &arg2) == 0);
    assert(pthread_join(t1, NULL) == 0);
    assert(pthread_join(t2, NULL) == 0);
    pthread_barrier_destroy(&bariyer);

    kilitlenme_izleyici_durdur();
    long tespit = tespit_edilen_kilitlenme_sayisi();
    printf("Deterministik deadlock senaryosu: tespit=%ld (zaman_asimi: C3=%d, C4=%d)\n",
           tespit, arg1.zaman_asimi_oldu, arg2.zaman_asimi_oldu);
    assert(tespit == 1);
    assert(arg1.zaman_asimi_oldu || arg2.zaman_asimi_oldu);

    /* Senaryo B: Dongusuz zaman asimi (C4 B'yi tutar ama A'yi istemez) -> 0 tespit */
    assert(deadlock_hazirla(&ayar) == 0);
    deadlock_izleyici_sifirla();
    kilitlenme_izleyici_baslat();

    assert(pthread_barrier_init(&bariyer, NULL, 2) == 0);
    DeterministikArg bekleyen = {"C3", &A, &B, &bariyer, 100, 0};
    SadeceTutArg tutan = {"C4", &B, &bariyer, 220};
    assert(pthread_create(&t1, NULL, deterministik_kilitlenme_thread, &bekleyen) == 0);
    assert(pthread_create(&t2, NULL, sadece_kilit_tut_thread, &tutan) == 0);
    assert(pthread_join(t1, NULL) == 0);
    assert(pthread_join(t2, NULL) == 0);
    pthread_barrier_destroy(&bariyer);

    kilitlenme_izleyici_durdur();
    long tespit_yok = tespit_edilen_kilitlenme_sayisi();
    printf("Dongusuz zaman asimi senaryosu: tespit=%ld (C3 zaman_asimi=%d)\n",
           tespit_yok, bekleyen.zaman_asimi_oldu);
    assert(bekleyen.zaman_asimi_oldu == 1);
    assert(tespit_yok == 0);

    tampon_yok_et(&A);
    tampon_yok_et(&B);
    puts("PASS: deterministik canli deadlock ve zaman asimi ayirimi testleri");
}

int main(void)
{
    zaman_baslat();
    log_ayarla(0);
    assert(log_baslat(stdout) == 0);

    test_wfg_ve_dfs_birim();
    test_izleyici_mukerrer_ve_hata();
    test_deterministik_canli_deadlock();

    assert(log_bitir() == 0);
    puts("DEADLOCK_TESTS_PASS");
    return 0;
}
