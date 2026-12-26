#define _POSIX_C_SOURCE 200809L

#include "../src/buffer.h"
#include "../src/config.h"
#include "../src/deadlock.h"
#include "../src/deadlock_monitor.h"
#include "../src/metrics.h"
#include "../src/thread_ortak.h"
#include "../src/common/utils.h"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

/* 1) Çekişmesiz tampon işlemi: bloke süresi tam 0 olmalı. */
static void test_cekismesiz_islem(void)
{
    Tampon t;
    TamponOlcum o;
    int val = 0;

    assert(tampon_olustur(&t, "A", 4) == TAMPON_TAMAM);
    assert(tampon_ekle_olcumlu(&t, "P1", 42, &o) == TAMPON_TAMAM);
    assert(o.mutex_bekleme_ns == 0);
    assert(o.kosul_bekleme_ns == 0);
    assert(o.toplam_bloke_ns == 0);

    assert(tampon_cikar_olcumlu(&t, "C1", &val, &o) == TAMPON_TAMAM);
    assert(val == 42);
    assert(o.mutex_bekleme_ns == 0);
    assert(o.kosul_bekleme_ns == 0);
    assert(o.toplam_bloke_ns == 0);

    tampon_yok_et(&t);
    puts("PASS [1/10]: cekismesiz tampon islemi (bloke=0)");
}

typedef struct {
    Tampon *t;
    pthread_barrier_t *bar;
    int tut_ms;
} TutArg;

static void *kilit_tut_fn(void *arg)
{
    TutArg *a = (TutArg *)arg;
    pthread_mutex_lock(&a->t->kilit);
    pthread_barrier_wait(a->bar);
    bekle_ms((uint64_t)a->tut_ms);
    pthread_mutex_unlock(&a->t->kilit);
    return NULL;
}

/* 2) Kontrollü mutex beklemesi: mutex_bekleme_ns yakalanmalı, kosul_bekleme_ns=0. */
static void test_kontrollu_mutex_bekleme(void)
{
    Tampon t;
    pthread_barrier_t bar;
    pthread_t th;
    TamponOlcum o;

    assert(tampon_olustur(&t, "A", 4) == TAMPON_TAMAM);
    assert(pthread_barrier_init(&bar, NULL, 2) == 0);

    TutArg arg = {&t, &bar, 80};
    assert(pthread_create(&th, NULL, kilit_tut_fn, &arg) == 0);
    pthread_barrier_wait(&bar);
    bekle_ms(10);

    uint64_t t0 = zaman_ns();
    assert(tampon_ekle_olcumlu(&t, "P1", 7, &o) == TAMPON_TAMAM);
    uint64_t t1 = zaman_ns();

    assert(pthread_join(th, NULL) == 0);
    pthread_barrier_destroy(&bar);

    assert(o.mutex_bekleme_ns >= UINT64_C(40000000)); /* >= 40 ms (WSL toleranslı) */
    assert(o.kosul_bekleme_ns == 0);
    assert(o.toplam_bloke_ns == o.mutex_bekleme_ns);
    assert(o.toplam_bloke_ns <= (t1 - t0));

    tampon_yok_et(&t);
    puts("PASS [2/10]: kontrollu mutex beklemesi");
}

typedef struct {
    Tampon *t;
    int gecikme_ms;
    int ekle_mi; /* 1: ekle, 0: cikar, -1: kapat */
} GecikmeliArg;

static void *gecikmeli_islem_fn(void *arg)
{
    GecikmeliArg *a = (GecikmeliArg *)arg;
    int d = 0;
    bekle_ms((uint64_t)a->gecikme_ms);
    if (a->ekle_mi == 1) {
        (void)tampon_ekle(a->t, "P1", 99, NULL);
    } else if (a->ekle_mi == 0) {
        (void)tampon_cikar(a->t, "C1", &d, NULL);
    } else {
        tampon_kapat(a->t);
    }
    return NULL;
}

/* 3) Boş tampon nedeniyle tüketici beklemesi. */
static void test_bos_tampon_tuketici_bekleme(void)
{
    Tampon t;
    pthread_t th;
    TamponOlcum o;
    int d = 0;

    assert(tampon_olustur(&t, "A", 2) == TAMPON_TAMAM);
    GecikmeliArg arg = {&t, 80, 1};
    assert(pthread_create(&th, NULL, gecikmeli_islem_fn, &arg) == 0);

    assert(tampon_cikar_olcumlu(&t, "C1", &d, &o) == TAMPON_TAMAM);
    assert(pthread_join(th, NULL) == 0);
    assert(d == 99);
    assert(o.kosul_bekleme_ns >= UINT64_C(45000000));
    assert(o.toplam_bloke_ns == o.mutex_bekleme_ns + o.kosul_bekleme_ns);

    tampon_yok_et(&t);
    puts("PASS [3/10]: bos tampon nedeniyle tuketici beklemesi");
}

/* 4) Dolu tampon nedeniyle üretici beklemesi. */
static void test_dolu_tampon_uretici_bekleme(void)
{
    Tampon t;
    pthread_t th;
    TamponOlcum o;

    assert(tampon_olustur(&t, "A", 1) == TAMPON_TAMAM);
    assert(tampon_ekle(&t, "P1", 1, NULL) == TAMPON_TAMAM);

    GecikmeliArg arg = {&t, 80, 0};
    assert(pthread_create(&th, NULL, gecikmeli_islem_fn, &arg) == 0);

    assert(tampon_ekle_olcumlu(&t, "P1", 2, &o) == TAMPON_TAMAM);
    assert(pthread_join(th, NULL) == 0);
    assert(o.kosul_bekleme_ns >= UINT64_C(45000000));
    assert(o.toplam_bloke_ns == o.mutex_bekleme_ns + o.kosul_bekleme_ns);

    tampon_yok_et(&t);
    puts("PASS [4/10]: dolu tampon nedeniyle uretici beklemesi");
}

/* 5) Kaynak çekişmesi var, deadlock yok + 6) Gerçek döngüsel deadlock. */
static void test_cekisme_ve_deadlock_analiz(void)
{
    DeadlockDurum d;
    DeadlockAnaliz analiz;

    /* Senaryo 5: T0 A'yı tutuyor, T1 ve T2 A kilidini bekliyor, T3 B koşul bekliyor -> çekişme var, deadlock=0 */
    memset(&d, 0, sizeof(d));
    d.thread_sayisi = 4;
    d.kaynak_sayisi = 2;
    strcpy(d.threadler[0].ad, "P1");
    strcpy(d.threadler[1].ad, "P2");
    strcpy(d.threadler[2].ad, "C1");
    strcpy(d.threadler[3].ad, "C2");
    strcpy(d.kaynaklar[0].ad, "A");
    strcpy(d.kaynaklar[1].ad, "B");

    d.kaynaklar[0].sahip = 0;  /* P1 holds A */
    d.kaynaklar[1].sahip = -1; /* B has no owner */
    d.threadler[0].bekleme_turu = BEKLEMIYOR;
    d.threadler[0].beklenen_kaynak = -1;
    d.threadler[1].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[1].beklenen_kaynak = 0;
    d.threadler[1].bekleme_baslangic_ms = 1000;
    d.threadler[2].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[2].beklenen_kaynak = 0;
    d.threadler[2].bekleme_baslangic_ms = 1020;
    d.threadler[3].bekleme_turu = KOSUL_BEKLIYOR;
    d.threadler[3].beklenen_kaynak = 1;
    d.threadler[3].bekleme_baslangic_ms = 1050;

    assert(deadlock_analiz_et(&d, 1100, &analiz) == 0);
    assert(analiz.dongu_sayisi == 0);
    assert(analiz.bloke_sayisi == 3);
    assert(analiz.blokeler[0].bekleme_turu == KILIT_BEKLIYOR && analiz.blokeler[0].bekleme_suresi_ms == 100);
    assert(analiz.blokeler[1].bekleme_turu == KILIT_BEKLIYOR && analiz.blokeler[1].bekleme_suresi_ms == 80);
    assert(analiz.blokeler[2].bekleme_turu == KOSUL_BEKLIYOR && analiz.blokeler[2].bekleme_suresi_ms == 50);
    assert(analiz.cekisme_sayisi == 1);
    assert(strcmp(analiz.cekismeler[0].kaynak_adi, "A") == 0);
    assert(strcmp(analiz.cekismeler[0].sahip_adi, "P1") == 0);
    assert(analiz.cekismeler[0].kilit_bekleyen_sayisi == 2);
    assert(analiz.cekismeler[0].kosul_bekleyen_sayisi == 0);
    puts("PASS [5/10]: kaynak cekismesi var, deadlock yok (bloke ve kosul ayrimi dahil)");

    /* Senaryo 6: C3 (A->B) ve C4 (B->A) gerçek döngüsel deadlock */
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
    d.threadler[0].bekleme_baslangic_ms = 2000;
    d.threadler[1].bekleme_turu = KILIT_BEKLIYOR;
    d.threadler[1].beklenen_kaynak = 0;
    d.threadler[1].bekleme_baslangic_ms = 2005;

    assert(deadlock_analiz_et(&d, 2050, &analiz) == 0);
    assert(analiz.dongu_sayisi == 1);
    assert(analiz.dongu_id[0] == 0 && analiz.dongu_id[1] == 0);
    assert(analiz.bloke_sayisi == 2);
    assert(analiz.cekisme_sayisi == 2);
    puts("PASS [6/10]: gercek dongusel deadlock analizi");
}

/* 7) Zaman aşımı var, deadlock yok (canlı izleyici ile). */
static void test_zaman_asimi_deadlock_yok(void)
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
    assert(tampon_ekle(&A, "C3", 10, NULL) == TAMPON_TAMAM);

    assert(deadlock_hazirla(&ayar) == 0);
    deadlock_izleyici_sifirla();
    kilitlenme_izleyici_baslat();

    pthread_barrier_t bar;
    assert(pthread_barrier_init(&bar, NULL, 2) == 0);
    TutArg tut = {&B, &bar, 220};
    pthread_t th;
    assert(pthread_create(&th, NULL, kilit_tut_fn, &tut) == 0);
    pthread_barrier_wait(&bar);
    bekle_ms(10);

    int deger = 0;
    TamponOlcum o;
    int rc = tampon_aktar_olcumlu(&A, &B, "C3", 90, &deger, &o);
    assert(pthread_join(th, NULL) == 0);
    pthread_barrier_destroy(&bar);

    kilitlenme_izleyici_durdur();
    assert(rc == TAMPON_ZAMAN_ASIMI);
    assert(o.mutex_bekleme_ns >= UINT64_C(60000000));
    assert(tespit_edilen_kilitlenme_sayisi() == 0);

    tampon_yok_et(&A);
    tampon_yok_et(&B);
    puts("PASS [7/10]: zaman asimi var, deadlock yok");
}

/* 8) Birden fazla bekleme aralığında çift sayım kontrolü. */
static void test_cift_sayim_kontrolu(void)
{
    thread_metrics_t m;
    metrics_init(&m, "P1");

    assert(metrics_islem_bekleme(&m, 1000000, 0) == 0);
    assert(metrics_islem_bekleme(&m, 5000000, 4200000) == 0);
    assert(metrics_islem_bekleme(&m, 8000000, 7500000) == 0);
    assert(m.bekleme_sayisi == 3);
    assert(m.bekleme_ns == 14000000);
    assert(m.bloke_ns == 11700000);
    assert(m.bloke_ns <= m.bekleme_ns);

    /* Geçersiz (bloke > islem) ve taşma denetimi */
    assert(metrics_islem_bekleme(&m, 100, 200) == EINVAL);
    assert(metrics_islem_bekleme(&m, UINT64_MAX - 1, 0) == EOVERFLOW);
    assert(m.bekleme_sayisi == 3);
    puts("PASS [8/10]: birden fazla aralikta cift sayim ve tasma kontrolu");
}

/* 9) İşlem/uyku süresi ile bloke süresinin ayrıştırılması. */
static void test_islem_ve_bloke_ayrimi(void)
{
    Tampon A;
    ThreadAyari ayar;
    ThreadBaglam baglam;
    pthread_t th;
    int calisiyor = 1;

    assert(tampon_olustur(&A, "A", 10) == TAMPON_TAMAM);
    memset(&ayar, 0, sizeof(ayar));
    strcpy(ayar.ad, "P1");
    ayar.tur = URETICI;
    ayar.giris_tampon = TAMPON_YOK;
    ayar.cikis_tampon = 0;
    ayar.sure_ms = 120;

    memset(&baglam, 0, sizeof(baglam));
    baglam.ayar = &ayar;
    baglam.cikis = &A;
    baglam.calisiyor = &calisiyor;
    metrics_init(&baglam.metrik, ayar.ad);

    assert(pthread_create(&th, NULL, uretici_calis, &baglam) == 0);
    bekle_ms(320);
    __atomic_store_n(&calisiyor, 0, __ATOMIC_SEQ_CST);
    tampon_kapat(&A);
    assert(pthread_join(th, NULL) == 0);

    assert(baglam.metrik.ilk_uretim >= 2);
    assert(baglam.ist.hesaplama_uyku_ns >= UINT64_C(200000000));
    assert(baglam.metrik.bloke_ns == 0);
    assert(baglam.metrik.bloke_ns <= baglam.metrik.bekleme_ns);

    tampon_yok_et(&A);
    puts("PASS [9/10]: islem/uyku suresi ile bloke suresinin ayristirilmasi");
}

/* 10) Transfer ve sonlandırma sırasında ölçüm doğruluğu (kesilen bekleme + yarım aktarım). */
static void test_transfer_ve_sonlandirma(void)
{
    /* 10a) Kapanışla kesilen beklemenin ölçülmesi */
    Tampon A;
    pthread_t th;
    TamponOlcum o;
    int d = 0;

    assert(tampon_olustur(&A, "A", 2) == TAMPON_TAMAM);
    GecikmeliArg k_arg = {&A, 80, -1};
    assert(pthread_create(&th, NULL, gecikmeli_islem_fn, &k_arg) == 0);
    assert(tampon_cikar_olcumlu(&A, "C1", &d, &o) == TAMPON_KAPANDI);
    assert(pthread_join(th, NULL) == 0);
    assert(o.kosul_bekleme_ns >= UINT64_C(45000000));
    tampon_yok_et(&A);

    /* 10b) Ara aktarımda yarım aktarım ve kesilen bekleme muhasebesi */
    Tampon B, C;
    assert(tampon_olustur(&B, "B", 2) == TAMPON_TAMAM);
    assert(tampon_olustur(&C, "C", 1) == TAMPON_TAMAM);
    assert(tampon_ekle(&B, "P1", 11, NULL) == TAMPON_TAMAM);
    assert(tampon_ekle(&C, "P2", 22, NULL) == TAMPON_TAMAM); /* C dolu! */

    ThreadAyari ayar;
    ThreadBaglam baglam;
    int calisiyor = 1;
    memset(&ayar, 0, sizeof(ayar));
    strcpy(ayar.ad, "C3");
    ayar.tur = TUKETICI;
    ayar.giris_tampon = 0;
    ayar.cikis_tampon = 1;
    ayar.sure_ms = 10;

    memset(&baglam, 0, sizeof(baglam));
    baglam.ayar = &ayar;
    baglam.giris = &B;
    baglam.cikis = &C;
    baglam.calisiyor = &calisiyor;
    metrics_init(&baglam.metrik, ayar.ad);

    assert(pthread_create(&th, NULL, tuketici_calis, &baglam) == 0);
    bekle_ms(90);
    __atomic_store_n(&calisiyor, 0, __ATOMIC_SEQ_CST);
    tampon_kapat(&B);
    tampon_kapat(&C);
    assert(pthread_join(th, NULL) == 0);

    assert(baglam.metrik.ara_tuketim == 1);
    assert(baglam.metrik.ara_uretim == 0);
    assert(baglam.metrik.bloke_ns >= UINT64_C(45000000));
    assert(baglam.metrik.bloke_ns <= baglam.metrik.bekleme_ns);

    tampon_yok_et(&B);
    tampon_yok_et(&C);
    puts("PASS [10/10]: transfer ve sonlandirma sirasinda olcum dogrulugu");
}

int main(void)
{
    zaman_baslat();
    log_ayarla(0);
    assert(log_baslat(stdout) == 0);

    test_cekismesiz_islem();
    test_kontrollu_mutex_bekleme();
    test_bos_tampon_tuketici_bekleme();
    test_dolu_tampon_uretici_bekleme();
    test_cekisme_ve_deadlock_analiz();
    test_zaman_asimi_deadlock_yok();
    test_cift_sayim_kontrolu();
    test_islem_ve_bloke_ayrimi();
    test_transfer_ve_sonlandirma();

    assert(log_bitir() == 0);
    puts("R6_METRICS_ANALYSIS_TESTS_PASS");
    return 0;
}
