/*
 * main.c
 * --------------------------------------------------------------
 * Programın giriş noktası.
 *
 * Kullanım:
 *     ./uretici_tuketici <config_dosyasi> [-s]
 *         -s : sessiz mod; ayrıntılı olay logları basılmaz, yalnızca
 *              başlangıç bilgisi ve sonuç özeti görünür (60 sn'lik
 *              deneylerde ekranı boğmamak için).
 *
 * Akış:
 *   1) Config dosyası okunur (config_oku - Kişi 2).
 *   2) Config'teki her tampon için sınırlı tampon oluşturulur.
 *   3) Kilitlenme modülü hazırlanır ve izleyicisi başlatılır (Kişi 2).
 *   4) Her iş parçacığı için bağlam hazırlanır ve thread başlatılır.
 *   5) "t" saniye beklenir (Ctrl+C ile erken de durdurulabilir).
 *   6) Kapanış: çalışma bayrağı indirilir, tamponlar kapatılarak
 *      bekleyen thread'ler uyandırılır, tüm thread'ler pthread_join
 *      ile beklenir.
 *   7) Her thread'in sayaçları toplanıp performans özeti yazdırılır.
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "buffer.h"
#include "config.h"
#include "thread_ortak.h"
#include "common/utils.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

/* ==============================================================
 * Kilitlenme izleyicisi ile bağlantı (Kişi 2 - deadlock.c)
 * --------------------------------------------------------------
 * Bu fonksiyonlar "weak" (zayıf) tanımlıdır: deadlock.c henüz yoksa
 * program yine derlenir ve bunlar hiçbir şey yapmaz. Kişi 2 aynı
 * isimlerle fonksiyon yazdığında otomatik olarak onunkiler kullanılır.
 * ============================================================== */
__attribute__((weak)) int deadlock_hazirla(const Ayarlar *a) { (void)a; return 0; }
__attribute__((weak)) void kilitlenme_izleyici_baslat(void) {}
__attribute__((weak)) void kilitlenme_izleyici_durdur(void) {}
__attribute__((weak)) long tespit_edilen_kilitlenme_sayisi(void) { return -1; }

/* Ctrl+C'ye basılınca 1 olur; ana döngü bunu görüp kapanışa geçer. */
static volatile sig_atomic_t durdurma_istegi = 0;

static void sinyal_yakala(int sinyal)
{
    (void)sinyal;
    durdurma_istegi = 1;
}

/* Programın nasıl çalıştırılacağını gösterir. */
static void kullanim_yazdir(const char *program)
{
    fprintf(stderr, "Kullanim: %s <config_dosyasi> [-s]\n", program);
    fprintf(stderr, "  -s : sessiz mod (yalnizca ozet yazdirilir)\n");
}

/*
 * Config'in thread'ler açısından tutarlı olup olmadığını kontrol eder.
 * (Kişi 2'nin ayrıştırıcısı da kontrol eder; bu ikinci bir güvenliktir.)
 */
static int ayarlari_dogrula(const Ayarlar *a)
{
    int i;

    if (a->tampon_sayisi <= 0 || a->thread_sayisi <= 0) {
        fprintf(stderr, "HATA: Config'te en az bir tampon ve bir thread olmali\n");
        return -1;
    }
    if (a->sure_sn <= 0) {
        fprintf(stderr, "HATA: Calisma suresi (t) pozitif olmali\n");
        return -1;
    }
    for (i = 0; i < a->thread_sayisi; i++) {
        const ThreadAyari *t = &a->threadler[i];
        int giris_gecersiz = t->giris_tampon != TAMPON_YOK &&
                             (t->giris_tampon < 0 || t->giris_tampon >= a->tampon_sayisi);
        int cikis_gecersiz = t->cikis_tampon != TAMPON_YOK &&
                             (t->cikis_tampon < 0 || t->cikis_tampon >= a->tampon_sayisi);

        if (giris_gecersiz || cikis_gecersiz) {
            fprintf(stderr, "HATA: %s gecersiz bir tampona bagli\n", t->ad);
            return -1;
        }
        if (t->tur == URETICI && t->cikis_tampon == TAMPON_YOK) {
            fprintf(stderr, "HATA: Uretici %s icin cikis tamponu yok (orn. %s>A)\n", t->ad, t->ad);
            return -1;
        }
        if (t->tur == TUKETICI && t->giris_tampon == TAMPON_YOK) {
            fprintf(stderr, "HATA: Tuketici %s icin giris tamponu yok (orn. A>%s)\n", t->ad, t->ad);
            return -1;
        }
        if (t->sure_ms <= 0) {
            fprintf(stderr, "HATA: %s icin sure tanimlanmamis (orn. %s:2)\n", t->ad, t->ad);
            return -1;
        }
    }
    return 0;
}

/* Thread'lerin sayaçlarını toplayıp performans özetini yazdırır. */
static void ozet_yazdir(const Ayarlar *a, const ThreadBaglam *baglam,
                        double gercek_sure_ms)
{
    long toplam_uretilen = 0, toplam_tuketilen = 0, toplam_kilitlenme = 0;
    long toplam_islem = 0;
    double toplam_bekleme = 0.0, toplam_bloke = 0.0;
    double sure_sn = gercek_sure_ms / 1000.0;
    struct rusage kullanim;
    double cpu_sn;
    long tespit;
    int i;

    printf("\n================ SONUC OZETI ================\n");
    printf("%-4s %-9s %8s %9s %12s %12s %10s\n",
           "ID", "Tur", "Uretti", "Tuketti", "Ort.bekl(ms)", "Bloke(ms)", "Kilitlenme");

    for (i = 0; i < a->thread_sayisi; i++) {
        const ThreadIstatistik *s = &baglam[i].ist;
        printf("%-4s %-9s %8ld %9ld %12.3f %12.1f %10ld\n",
               a->threadler[i].ad,
               a->threadler[i].tur == URETICI ? "uretici" : "tuketici",
               s->uretilen, s->tuketilen,
               s->bekleme_sayisi ? s->toplam_bekleme_ms / s->bekleme_sayisi : 0.0,
               s->toplam_bloke_ms, s->kilitlenme_sayisi);

        toplam_uretilen += s->uretilen;
        toplam_tuketilen += s->tuketilen;
        toplam_bekleme += s->toplam_bekleme_ms;
        toplam_islem += s->bekleme_sayisi;
        toplam_bloke += s->toplam_bloke_ms;
        toplam_kilitlenme += s->kilitlenme_sayisi;
    }

    /* CPU kullanımı: işlemcinin bu programa harcadığı süre / geçen gerçek süre */
    getrusage(RUSAGE_SELF, &kullanim);
    cpu_sn = kullanim.ru_utime.tv_sec + kullanim.ru_utime.tv_usec / 1e6 +
             kullanim.ru_stime.tv_sec + kullanim.ru_stime.tv_usec / 1e6;

    printf("---------------------------------------------\n");
    printf("Calisma suresi            : %.2f sn\n", sure_sn);
    printf("Toplam uretilen           : %ld\n", toplam_uretilen);
    printf("Toplam tuketilen          : %ld\n", toplam_tuketilen);
    printf("Verim (throughput)        : %.1f oge/sn (tuketilen)\n",
           sure_sn > 0 ? toplam_tuketilen / sure_sn : 0.0);
    printf("Ortalama bekleme suresi   : %.3f ms / islem\n",
           toplam_islem ? toplam_bekleme / toplam_islem : 0.0);
    printf("Toplam bloke kalma suresi : %.1f ms (thread basina ort. %.1f ms)\n",
           toplam_bloke, toplam_bloke / a->thread_sayisi);
    printf("CPU kullanimi             : %.1f%% (%.2f sn islemci zamani)\n",
           sure_sn > 0 ? 100.0 * cpu_sn / sure_sn : 0.0, cpu_sn);
    printf("Kilitlenme (zaman asimi)  : %ld kez, %.2f kez/dakika\n",
           toplam_kilitlenme, sure_sn > 0 ? toplam_kilitlenme * 60.0 / sure_sn : 0.0);

    tespit = tespit_edilen_kilitlenme_sayisi();
    if (tespit >= 0) {
        printf("Kilitlenme (izleyici)     : %ld kez tespit edildi\n", tespit);
    }
    printf("=============================================\n");
}

int main(int argc, char *argv[])
{
    Ayarlar ayarlar;
    Tampon tamponlar[MAKS_TAMPON];
    ThreadBaglam baglam[MAKS_THREAD];
    pthread_t idler[MAKS_THREAD];
    int baslatilan_thread = 0;
    int calisiyor = 1;
    double bitis_ms, gercek_sure_ms;
    int i;

    /* ---------- 0) Komut satırı argümanları ---------- */
    if (argc < 2 || argc > 3) {
        kullanim_yazdir(argv[0]);
        return 1;
    }
    if (argc == 3) {
        if (strcmp(argv[2], "-s") != 0) {
            kullanim_yazdir(argv[0]);
            return 1;
        }
        log_ayarla(0);
    }

    zaman_baslat();

    /* ---------- 1) Config dosyasını oku ---------- */
    memset(&ayarlar, 0, sizeof(ayarlar));
    if (config_oku(argv[1], &ayarlar) != 0) {
        fprintf(stderr, "HATA: '%s' config dosyasi okunamadi\n", argv[1]);
        return 1;
    }
    if (ayarlari_dogrula(&ayarlar) != 0) {
        return 1;
    }
    config_yazdir(&ayarlar);

    /* ---------- 2) Tamponları oluştur ---------- */
    for (i = 0; i < ayarlar.tampon_sayisi; i++) {
        if (tampon_olustur(&tamponlar[i], ayarlar.tamponlar[i].ad,
                           ayarlar.tamponlar[i].kapasite) != TAMPON_TAMAM) {
            /* Önceden oluşturulanları temizleyip çık. */
            while (--i >= 0) {
                tampon_yok_et(&tamponlar[i]);
            }
            return 1;
        }
    }

    /* Ctrl+C gelirse programı düzgün kapatabilmek için sinyali yakala. */
    signal(SIGINT, sinyal_yakala);

    /* ---------- 3) Kilitlenme modülünü hazırla ve izleyiciyi başlat ---------- */
    /* Takip tablosu, thread'ler kilit almaya başlamadan önce kurulmalıdır. */
    if (deadlock_hazirla(&ayarlar) != 0) {
        fprintf(stderr, "HATA: Kilitlenme modulu hazirlanamadi\n");
        for (i = 0; i < ayarlar.tampon_sayisi; i++) {
            tampon_yok_et(&tamponlar[i]);
        }
        return 1;
    }
    kilitlenme_izleyici_baslat();

    /* ---------- 4) Thread'leri başlat ---------- */
    printf("Sistem baslatiliyor: %d tampon, %d thread, %d sn%s\n",
           ayarlar.tampon_sayisi, ayarlar.thread_sayisi, ayarlar.sure_sn,
           ayarlar.kilitlenme_modu ? ", kilitlenme modu ACIK" : "");

    for (i = 0; i < ayarlar.thread_sayisi; i++) {
        const ThreadAyari *t = &ayarlar.threadler[i];
        void *(*fonksiyon)(void *) = (t->tur == URETICI) ? uretici_calis : tuketici_calis;

        memset(&baglam[i], 0, sizeof(baglam[i]));
        baglam[i].ayar = t;
        baglam[i].giris = (t->giris_tampon == TAMPON_YOK) ? NULL : &tamponlar[t->giris_tampon];
        baglam[i].cikis = (t->cikis_tampon == TAMPON_YOK) ? NULL : &tamponlar[t->cikis_tampon];
        baglam[i].kilitlenme_modu = ayarlar.kilitlenme_modu;
        baglam[i].calisiyor = &calisiyor;

        if (pthread_create(&idler[i], NULL, fonksiyon, &baglam[i]) != 0) {
            fprintf(stderr, "HATA: %s thread'i baslatilamadi\n", t->ad);
            break;  /* Başlatılabilenlerle kapanışa geç */
        }
        baslatilan_thread++;
    }

    /* ---------- 5) Çalışma süresi boyunca bekle ---------- */
    /* 100 ms'lik adımlarla bekleniyor ki Ctrl+C'ye hızlı tepki verilsin. */
    bitis_ms = zaman_ms() + ayarlar.sure_sn * 1000.0;
    while (baslatilan_thread == ayarlar.thread_sayisi &&
           zaman_ms() < bitis_ms && !durdurma_istegi) {
        bekle_ms(100);
    }
    if (durdurma_istegi) {
        printf("\nCtrl+C alindi, sistem kapatiliyor...\n");
    }

    /* ---------- 6) Düzgün kapanış ---------- */
    log_yaz("Calisma suresi doldu, thread'ler durduruluyor");
    __atomic_store_n(&calisiyor, 0, __ATOMIC_SEQ_CST);

    /* Tamponlarda uyuyan thread'leri uyandır; TAMPON_KAPANDI alıp çıkacaklar. */
    for (i = 0; i < ayarlar.tampon_sayisi; i++) {
        tampon_kapat(&tamponlar[i]);
    }
    for (i = 0; i < baslatilan_thread; i++) {
        pthread_join(idler[i], NULL);
    }
    gercek_sure_ms = zaman_ms();

    kilitlenme_izleyici_durdur();

    /* ---------- 7) Sonuç özeti ---------- */
    /* Özet her zaman görünsün diye sessiz modda da log tekrar açılır. */
    log_ayarla(1);
    ozet_yazdir(&ayarlar, baglam, gercek_sure_ms);

    for (i = 0; i < ayarlar.tampon_sayisi; i++) {
        tampon_yok_et(&tamponlar[i]);
    }
    return 0;
}
