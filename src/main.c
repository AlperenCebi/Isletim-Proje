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
 *   1) Config dosyası okunur ve doğrulanır (config.c).
 *   2) Config'teki her tampon için sınırlı tampon oluşturulur (buffer.c).
 *   3) Kilitlenme modülü hazırlanır ve arka plan izleyicisi başlatılır.
 *   4) Her iş parçacığı için bağlam ve metrikler hazırlanır, thread başlatılır.
 *   5) "t" saniye beklenir (SIGINT/SIGTERM ile kontrollü erken kapanış).
 *   6) Kapanış: çalışma bayrağı indirilir, tamponlar kapatılarak
 *      bekleyen thread'ler uyandırılır ve pthread_join ile toplanır.
 *   7) Performans özeti ve öğe korunumu muhasebesi yazdırılır (metrics.c).
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "buffer.h"
#include "config.h"
#include "metrics.h"
#include "thread_ortak.h"
#include "common/utils.h"

#include <inttypes.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ==============================================================
 * Kilitlenme izleyicisi ile bağlantı (deadlock.c + deadlock_monitor.c)
 * --------------------------------------------------------------
 * Bu fonksiyonlar "weak" (zayıf) tanımlıdır: izleyici modülü
 * bağlandığında otomatik olarak gerçek fonksiyonlar kullanılır.
 * ============================================================== */
__attribute__((weak)) int deadlock_hazirla(const Ayarlar *a) { (void)a; return 0; }
__attribute__((weak)) void kilitlenme_izleyici_baslat(void) {}
__attribute__((weak)) void kilitlenme_izleyici_durdur(void) {}
__attribute__((weak)) long tespit_edilen_kilitlenme_sayisi(void) { return -1; }
__attribute__((weak)) long tespit_edilen_bloke_olay_sayisi(void) { return -1; }
__attribute__((weak)) long tespit_edilen_cekisme_olay_sayisi(void) { return -1; }

/* Ctrl+C / SIGTERM gelince 1 olur; ana döngü bunu görüp kapanışa geçer. */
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
 * Config'in thread'ler açısından tutarlılığını ikinci katman olarak denetler.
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
        if (t->giris_tampon != TAMPON_YOK && t->giris_tampon == t->cikis_tampon) {
            fprintf(stderr, "HATA: %s ayni tampona hem giris hem cikis bagli olamaz\n", t->ad);
            return -1;
        }
        if (t->sure_ms <= 0) {
            fprintf(stderr, "HATA: %s icin sure tanimlanmamis (orn. %s:2)\n", t->ad, t->ad);
            return -1;
        }
    }
    return 0;
}

/*
 * Thread'lerin sayaçlarını toplayıp performans özetini ve öğe korunumu
 * kontrolünü yazdırır. Tutarsızlık veya metrik/izleyici hatası varsa -1 döner.
 */
static int ozet_yazdir(const Ayarlar *a, const ThreadBaglam *baglam,
                       const Tampon *tamponlar, uint64_t sure_ns,
                       bool cpu_gecerli, uint64_t cpu_ns, long tespit_edilen)
{
    thread_metrics_t metrikler[MAKS_THREAD];
    metrics_summary_t ozet;
    long toplam_zaman_asimi = 0;
    uint64_t tamponda_kalan = 0;
    uint64_t yarim_aktarim = 0;
    uint64_t toplam_mutex_ns = 0;
    uint64_t toplam_kosul_ns = 0;
    uint64_t toplam_uyku_ns = 0;
    int hata = 0;
    int i;

    for (i = 0; i < a->thread_sayisi; i++) {
        metrikler[i] = baglam[i].metrik;
        toplam_zaman_asimi += baglam[i].ist.kilitlenme_sayisi;
        toplam_mutex_ns += baglam[i].ist.mutex_bekleme_ns;
        toplam_kosul_ns += baglam[i].ist.kosul_bekleme_ns;
        toplam_uyku_ns += baglam[i].ist.hesaplama_uyku_ns;
    }
    for (i = 0; i < a->tampon_sayisi; i++) {
        if (tamponlar[i].sayi < 0) {
            fprintf(stderr, "HATA: %s tamponunda negatif eleman sayisi (%d)\n",
                    tamponlar[i].ad, tamponlar[i].sayi);
            hata = 1;
        } else {
            tamponda_kalan += (uint64_t)tamponlar[i].sayi;
        }
    }

    uint64_t ozet_deadlock = (tespit_edilen >= 0) ? (uint64_t)tespit_edilen : 0;
    if (tespit_edilen < 0) {
        fprintf(stderr, "HATA: Deadlock izleyicisi hatali/baslatilamadi (tespit=%ld)\n",
                tespit_edilen);
        hata = 1;
    }

    if (sure_ns == 0) {
        sure_ns = 1;
    }

    int mrc = metrics_ozet(metrikler, (size_t)a->thread_sayisi, sure_ns,
                           ozet_deadlock, cpu_gecerli, cpu_ns, &ozet);
    if (mrc != 0) {
        fprintf(stderr, "HATA: Performans ozeti hesaplanamadi (rc=%d)\n", mrc);
        return -1;
    }

    printf("\n================ SONUC OZETI ================\n");
    printf("%-4s %-9s %8s %9s %12s %12s %10s\n",
           "ID", "Tur", "Uretti", "Tuketti", "Ort.bekl(ms)", "Bloke(ms)", "ZamanAsimi");

    for (i = 0; i < a->thread_sayisi; i++) {
        const ThreadIstatistik *s = &baglam[i].ist;
        const thread_metrics_t *m = &metrikler[i];
        double ort_bekl = m->bekleme_sayisi
            ? (double)m->bekleme_ns / (double)m->bekleme_sayisi / 1e6
            : 0.0;
        printf("%-4s %-9s %8" PRIu64 " %9" PRIu64 " %12.3f %12.3f %10ld\n",
               a->threadler[i].ad,
               a->threadler[i].tur == URETICI ? "uretici" : "tuketici",
               m->ilk_uretim + m->ara_uretim,
               m->nihai_tuketim + m->ara_tuketim,
               ort_bekl,
               (double)m->bloke_ns / 1e6,
               s->kilitlenme_sayisi);
    }

    printf("---------------------------------------------\n");
    printf("Kilitlenme (zaman asimi)  : %ld kez, %.2f kez/dakika\n",
           toplam_zaman_asimi,
           ozet.sure_sn > 0.0 ? (double)toplam_zaman_asimi * 60.0 / ozet.sure_sn : 0.0);
    if (tespit_edilen >= 0) {
        printf("Kilitlenme (izleyici WFG) : %ld kez tespit edildi\n", tespit_edilen);
    } else {
        printf("Kilitlenme (izleyici WFG) : HATA (izleyici gecersiz)\n");
    }

    if (metrics_yaz(stdout, metrikler, (size_t)a->thread_sayisi, &ozet) != 0) {
        fprintf(stderr, "HATA: Performans ozeti yazdirilamadi\n");
        hata = 1;
    }

    /* Öğe korunumu muhasebesi:
     * ilk_uretim == nihai_tuketim + tamponda_kalan + yarim_aktarim
     * (yarim_aktarim = ara_tuketim - ara_uretim)
     */
    int korunum_tutarli = 0;
    if (ozet.ara_tuketim >= ozet.ara_uretim) {
        yarim_aktarim = ozet.ara_tuketim - ozet.ara_uretim;
        korunum_tutarli = (ozet.ilk_uretim ==
                           ozet.nihai_tuketim + tamponda_kalan + yarim_aktarim);
    }

    printf("tamponda_kalan=%" PRIu64 "\nyarim_aktarim=%" PRIu64
           "\nmutex_bekleme_ms=%.6f\nkosul_bekleme_ms=%.6f\nhesaplama_uyku_ms=%.6f"
           "\nbloke_olay_sayisi=%ld\ncekisme_olay_sayisi=%ld"
           "\noge_korunumu=%s\n",
           tamponda_kalan, yarim_aktarim,
           (double)toplam_mutex_ns / 1e6,
           (double)toplam_kosul_ns / 1e6,
           (double)toplam_uyku_ns / 1e6,
           tespit_edilen_bloke_olay_sayisi(),
           tespit_edilen_cekisme_olay_sayisi(),
           korunum_tutarli ? "TUTARLI" : "HATA");
    printf("=============================================\n");

    if (!korunum_tutarli) {
        fprintf(stderr,
                "HATA: Oge korunumu bozuldu (ilk_uretim=%" PRIu64
                ", nihai_tuketim=%" PRIu64 ", tamponda_kalan=%" PRIu64
                ", ara_tuketim=%" PRIu64 ", ara_uretim=%" PRIu64 ")\n",
                ozet.ilk_uretim, ozet.nihai_tuketim, tamponda_kalan,
                ozet.ara_tuketim, ozet.ara_uretim);
        hata = 1;
    }

    return hata ? -1 : 0;
}

int main(int argc, char *argv[])
{
    Ayarlar ayarlar;
    Tampon tamponlar[MAKS_TAMPON];
    ThreadBaglam baglam[MAKS_THREAD];
    pthread_t idler[MAKS_THREAD];
    int baslatilan_thread = 0;
    int calisiyor = 1;
    uint64_t olcum_bas_ns = 0, olcum_son_ns = 0;
    uint64_t cpu_bas_ns = 0, cpu_son_ns = 0;
    int cpu_bas_rc = -1, cpu_son_rc = -1;
    int cikis_kodu = 0;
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
    if (log_baslat(stdout) != 0) {
        fprintf(stderr, "Log baslatilamadi\n");
        return 1;
    }

    /* ---------- 1) Config dosyasını oku ---------- */
    memset(&ayarlar, 0, sizeof(ayarlar));
    if (config_oku(argv[1], &ayarlar) != 0) {
        fprintf(stderr, "HATA: '%s' config dosyasi okunamadi\n", argv[1]);
        log_bitir();
        return 1;
    }
    if (ayarlari_dogrula(&ayarlar) != 0) {
        log_bitir();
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
            log_bitir();
            return 1;
        }
    }

    /* Ctrl+C / SIGTERM gelirse programı düzgün kapatabilmek için sinyalleri yakala. */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sinyal_yakala;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* ---------- 3) Kilitlenme modülünü hazırla ve izleyiciyi başlat ---------- */
    /* Takip tablosu, thread'ler kilit almaya başlamadan önce kurulmalıdır. */
    if (deadlock_hazirla(&ayarlar) != 0) {
        fprintf(stderr, "HATA: Kilitlenme modulu hazirlanamadi\n");
        for (i = 0; i < ayarlar.tampon_sayisi; i++) {
            tampon_yok_et(&tamponlar[i]);
        }
        log_bitir();
        return 1;
    }
    kilitlenme_izleyici_baslat();
    if (tespit_edilen_kilitlenme_sayisi() < 0) {
        fprintf(stderr, "HATA: Kilitlenme izleyicisi baslatilamadi\n");
        kilitlenme_izleyici_durdur();
        for (i = 0; i < ayarlar.tampon_sayisi; i++) {
            tampon_yok_et(&tamponlar[i]);
        }
        log_bitir();
        return 1;
    }

    /* ---------- 4) Thread'leri başlat ---------- */
    printf("Sistem baslatiliyor: %d tampon, %d thread, %d sn%s\n",
           ayarlar.tampon_sayisi, ayarlar.thread_sayisi, ayarlar.sure_sn,
           ayarlar.kilitlenme_modu ? ", kilitlenme modu ACIK" : "");

    memset(baglam, 0, sizeof(baglam));
    for (i = 0; i < ayarlar.thread_sayisi; i++) {
        const ThreadAyari *t = &ayarlar.threadler[i];
        baglam[i].ayar = t;
        baglam[i].giris = (t->giris_tampon == TAMPON_YOK) ? NULL : &tamponlar[t->giris_tampon];
        baglam[i].cikis = (t->cikis_tampon == TAMPON_YOK) ? NULL : &tamponlar[t->cikis_tampon];
        baglam[i].kilitlenme_modu = ayarlar.kilitlenme_modu;
        baglam[i].calisiyor = &calisiyor;
        metrics_init(&baglam[i].metrik, t->ad);
    }

    /* Ölçüm aralığını thread başlatma anında başlat (CPU + duvar saati). */
    olcum_bas_ns = zaman_ns();
    cpu_bas_rc = metrics_cpu_ns(&cpu_bas_ns);

    for (i = 0; i < ayarlar.thread_sayisi; i++) {
        const ThreadAyari *t = &ayarlar.threadler[i];
        void *(*fonksiyon)(void *) = (t->tur == URETICI) ? uretici_calis : tuketici_calis;

        if (pthread_create(&idler[i], NULL, fonksiyon, &baglam[i]) != 0) {
            fprintf(stderr, "HATA: %s thread'i baslatilamadi\n", t->ad);
            cikis_kodu = 1;
            break;  /* Başlatılabilenlerle temiz kapanışa geç */
        }
        baslatilan_thread++;
    }

    /* ---------- 5) Çalışma süresi boyunca bekle ---------- */
    /* 100 ms'lik adımlarla bekleniyor ki SIGINT/SIGTERM'e hızlı tepki verilsin. */
    uint64_t hedef_sure_ns = (uint64_t)ayarlar.sure_sn * UINT64_C(1000000000);
    while (baslatilan_thread == ayarlar.thread_sayisi && !durdurma_istegi) {
        uint64_t simdi = zaman_ns();
        if (olcum_bas_ns != UINT64_MAX && simdi != UINT64_MAX &&
            simdi >= olcum_bas_ns && (simdi - olcum_bas_ns) >= hedef_sure_ns) {
            break;
        }
        bekle_ms(100);
    }
    if (durdurma_istegi) {
        printf("\nDurdurma sinyali alindi, sistem kapatiliyor...\n");
    }

    /* ---------- 6) Düzgün kapanış ---------- */
    log_yaz("MAIN", "Calisma suresi doldu, thread'ler durduruluyor");
    __atomic_store_n(&calisiyor, 0, __ATOMIC_SEQ_CST);

    /* Tamponlarda uyuyan thread'leri uyandır; TAMPON_KAPANDI alıp çıkacaklar. */
    for (i = 0; i < ayarlar.tampon_sayisi; i++) {
        tampon_kapat(&tamponlar[i]);
    }
    for (i = 0; i < baslatilan_thread; i++) {
        pthread_join(idler[i], NULL);
    }

    olcum_son_ns = zaman_ns();
    cpu_son_rc = metrics_cpu_ns(&cpu_son_ns);

    kilitlenme_izleyici_durdur();
    long tespit = tespit_edilen_kilitlenme_sayisi();

    /* ---------- 7) Sonuç özeti ---------- */
    log_ayarla(1);
    if (cikis_kodu == 0) {
        uint64_t sure_ns = (olcum_bas_ns != UINT64_MAX && olcum_son_ns != UINT64_MAX &&
                            olcum_son_ns > olcum_bas_ns)
            ? (olcum_son_ns - olcum_bas_ns) : 1;
        bool cpu_gecerli = (cpu_bas_rc == 0 && cpu_son_rc == 0 && cpu_son_ns >= cpu_bas_ns);
        uint64_t cpu_ns = cpu_gecerli ? (cpu_son_ns - cpu_bas_ns) : 0;

        if (ozet_yazdir(&ayarlar, baglam, tamponlar, sure_ns,
                        cpu_gecerli, cpu_ns, tespit) != 0) {
            cikis_kodu = 1;
        }
    }
    log_bitir();

    for (i = 0; i < ayarlar.tampon_sayisi; i++) {
        tampon_yok_et(&tamponlar[i]);
    }
    return cikis_kodu;
}
