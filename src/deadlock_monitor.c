/*
 * deadlock_monitor.c
 * --------------------------------------------------------------
 * Yerel kilitlenme, bloke thread ve kaynak çekişmesi izleyici modülü.
 *
 * Hakan'ın deadlock.c içindeki kaynak takip tablosu, bekleme grafiği
 * (deadlock_grafik_olustur) ve DFS döngü tespit algoritmasını
 * (deadlock_dongu_bul) koruyarak üç durumu ayrı ayrı analiz eder:
 *   A) Bloke olmuş thread'ler (KILIT_BEKLIYOR / KOSUL_BEKLIYOR + süre)
 *   B) Kaynak çekişmesi (sahip + bekleyen thread'ler)
 *   C) Gerçek WFG/DFS kilitlenme döngüleri (mükerrer tespit engelli)
 *
 * Not: Arka plan izleyicisi 10 ms aralıkla tarama yapar; 10 ms'den kısa
 * süren geçici kilit beklemeleri taramalar arasında gerçekleşebilir.
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "deadlock_monitor.h"
#include "common/utils.h"

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define IZLEYICI_ARALIK_MS 10
#define MAKS_AKTIF_DONGU   MAKS_THREAD

typedef enum {
    IZLEYICI_BASLATILMADI = 0,
    IZLEYICI_CALISIYOR    = 1,
    IZLEYICI_DURDU        = 2,
    IZLEYICI_HATA         = 3
} IzleyiciDurum;

typedef struct {
    uint64_t thread_mask;
    uint64_t bekleme_ozet;
} AktifDongu;

typedef struct {
    BeklemeTuru tur;
    int kaynak;
    uint64_t baslangic_ms;
} OncekiBloke;

/* İzleyici durumunu ve aktif döngü listesini koruyan senkronizasyon nesneleri. */
static pthread_mutex_t izleyici_kilidi = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  izleyici_kosulu = PTHREAD_COND_INITIALIZER;
static pthread_t       izleyici_tid;
static int             izleyici_thread_var = 0;
static int             dur_istegi = 0;
static IzleyiciDurum   izleyici_durum = IZLEYICI_BASLATILMADI;
static int             son_hata_kodu = 0;
static long            toplam_tespit = 0;
static long            toplam_bloke_olay = 0;
static long            toplam_cekisme_olay = 0;

static AktifDongu      aktif_donguler[MAKS_AKTIF_DONGU];
static int             aktif_dongu_sayisi = 0;
static OncekiBloke     onceki_blokeler[MAKS_THREAD];
static uint64_t        onceki_cekisme_mask[MAKS_TAMPON];

static uint64_t izleyici_simdi_ms(void)
{
    uint64_t ns = zaman_ns();
    if (ns == UINT64_MAX) {
        return 0;
    }
    return ns / UINT64_C(1000000);
}

/* Döngü üyelerinin (thread, beklenen kaynak, başlangıç zamanı) özetini üreten FNV-1a karması. */
static uint64_t fnv1a_karistir(uint64_t h, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        h ^= (v >> (i * 8)) & 0xFFu;
        h *= UINT64_C(1099511628211);
    }
    return h;
}

/* Aynı döngünün bir önceki taramada da aktif olup olmadığını kontrol eder (mükerrer tespiti önler). */
static int dongu_zaten_aktif_mi(const AktifDongu *d)
{
    for (int i = 0; i < aktif_dongu_sayisi; i++) {
        if (aktif_donguler[i].thread_mask == d->thread_mask &&
            aktif_donguler[i].bekleme_ozet == d->bekleme_ozet) {
            return 1;
        }
    }
    return 0;
}

/* Log satırı için aynı döngüdeki thread adlarını virgülle birleştirir. */
static void dongu_log_metni_olustur(const DeadlockDurum *durum,
                                    const int dongu_id[MAKS_THREAD],
                                    int cid, char *tampon, size_t boyut)
{
    size_t konum = 0;
    int ilk = 1;

    tampon[0] = '\0';
    for (int t = 0; t < durum->thread_sayisi; t++) {
        if (dongu_id[t] != cid) {
            continue;
        }
        int yazilan = snprintf(tampon + konum, boyut - konum, "%s%s",
                               ilk ? "" : ", ", durum->threadler[t].ad);
        if (yazilan < 0 || (size_t)yazilan >= boyut - konum) {
            break;
        }
        konum += (size_t)yazilan;
        ilk = 0;
    }
}

/*
 * Tutarlı bir anlık görüntü üzerinde bloke thread'leri, kaynak çekişmelerini
 * ve WFG/DFS deadlock döngülerini ayrı ayrı analiz eder.
 */
int deadlock_analiz_et(const DeadlockDurum *durum, uint64_t simdi_ms,
                       DeadlockAnaliz *analiz)
{
    if (durum == NULL || analiz == NULL) {
        return -1;
    }

    memset(analiz, 0, sizeof(*analiz));
    int bulunan = deadlock_dongu_bul(durum, analiz->dongu_id);
    if (bulunan < 0) {
        return -1;
    }
    analiz->dongu_sayisi = bulunan;

    /* A) Bloke olmuş thread'lerin tespiti (mutex ve koşul beklemesi ayrı). */
    for (int t = 0; t < durum->thread_sayisi; t++) {
        const ThreadDurumu *td = &durum->threadler[t];
        if (td->bekleme_turu == BEKLEMIYOR) {
            continue;
        }
        BlokeThreadBilgi *b = &analiz->blokeler[analiz->bloke_sayisi++];
        b->thread_indeks = t;
        snprintf(b->thread_adi, sizeof(b->thread_adi), "%s", td->ad);
        b->kaynak_indeks = td->beklenen_kaynak;
        if (td->beklenen_kaynak >= 0 && td->beklenen_kaynak < durum->kaynak_sayisi) {
            snprintf(b->kaynak_adi, sizeof(b->kaynak_adi), "%s",
                     durum->kaynaklar[td->beklenen_kaynak].ad);
        } else {
            snprintf(b->kaynak_adi, sizeof(b->kaynak_adi), "?");
        }
        b->bekleme_turu = td->bekleme_turu;
        if (td->bekleme_baslangic_ms > 0 && simdi_ms >= td->bekleme_baslangic_ms) {
            b->bekleme_suresi_ms = simdi_ms - td->bekleme_baslangic_ms;
        } else {
            b->bekleme_suresi_ms = 0;
        }
    }

    /* B) Kaynak çekişmesi tespiti: kaynak sahibi ve bekleyen thread'ler. */
    for (int r = 0; r < durum->kaynak_sayisi; r++) {
        int sahip = durum->kaynaklar[r].sahip;
        int bekleyenler[MAKS_THREAD];
        BeklemeTuru turler[MAKS_THREAD];
        int bekleyen_sayisi = 0;
        int kilit_bekleyen = 0;
        int kosul_bekleyen = 0;

        for (int t = 0; t < durum->thread_sayisi; t++) {
            const ThreadDurumu *td = &durum->threadler[t];
            if (td->bekleme_turu != BEKLEMIYOR && td->beklenen_kaynak == r) {
                bekleyenler[bekleyen_sayisi] = t;
                turler[bekleyen_sayisi] = td->bekleme_turu;
                bekleyen_sayisi++;
                if (td->bekleme_turu == KILIT_BEKLIYOR) {
                    kilit_bekleyen++;
                } else if (td->bekleme_turu == KOSUL_BEKLIYOR) {
                    kosul_bekleyen++;
                }
            }
        }

        /*
         * Kaynak çekişmesi ölçütü:
         *   - En az bir thread mutex bekliyorsa (KILIT_BEKLIYOR), veya
         *   - Kaynağın bir sahibi varken başka thread bekliyorsa, veya
         *   - Aynı kaynakta 2+ thread eşzamanlı bekliyorsa.
         */
        if (kilit_bekleyen > 0 || (sahip >= 0 && bekleyen_sayisi > 0) ||
            bekleyen_sayisi >= 2) {
            KaynakCekismeBilgi *c = &analiz->cekismeler[analiz->cekisme_sayisi++];
            c->kaynak_indeks = r;
            snprintf(c->kaynak_adi, sizeof(c->kaynak_adi), "%s",
                     durum->kaynaklar[r].ad);
            c->sahip_indeks = sahip;
            if (sahip >= 0 && sahip < durum->thread_sayisi) {
                snprintf(c->sahip_adi, sizeof(c->sahip_adi), "%s",
                         durum->threadler[sahip].ad);
            } else {
                snprintf(c->sahip_adi, sizeof(c->sahip_adi), "-");
            }
            c->bekleyen_sayisi = bekleyen_sayisi;
            c->kilit_bekleyen_sayisi = kilit_bekleyen;
            c->kosul_bekleyen_sayisi = kosul_bekleyen;
            for (int k = 0; k < bekleyen_sayisi; k++) {
                c->bekleyen_indeksler[k] = bekleyenler[k];
                c->bekleyen_turler[k] = turler[k];
            }
        }
    }

    return 0;
}

/* İzleyici sayaçlarını ve aktif döngü tablosunu temizler (izleyici durmuşken çağrılır). */
void deadlock_izleyici_sifirla(void)
{
    pthread_mutex_lock(&izleyici_kilidi);
    if (!izleyici_thread_var) {
        dur_istegi = 0;
        izleyici_durum = IZLEYICI_BASLATILMADI;
        son_hata_kodu = 0;
        toplam_tespit = 0;
        toplam_bloke_olay = 0;
        toplam_cekisme_olay = 0;
        aktif_dongu_sayisi = 0;
        memset(onceki_blokeler, 0, sizeof(onceki_blokeler));
        memset(onceki_cekisme_mask, 0, sizeof(onceki_cekisme_mask));
    }
    pthread_mutex_unlock(&izleyici_kilidi);
}

/*
 * Anlık kaynak durumunu deadlock_analiz_et() ile tarar, benzersiz döngüleri
 * (thread_mask + bekleme_ozet) ile eşleştirerek yalnızca yeni ortaya çıkan
 * kilitlenmeleri sayar; bloke thread ve kaynak çekişmesi olaylarını yalnızca
 * durum değiştiğinde kaydeder. Hata durumunda -1 döner.
 */
int deadlock_izleyici_tara_durum(const DeadlockDurum *durum)
{
    DeadlockAnaliz analiz;
    uint64_t simdi_ms = izleyici_simdi_ms();

    if (deadlock_analiz_et(durum, simdi_ms, &analiz) != 0) {
        pthread_mutex_lock(&izleyici_kilidi);
        izleyici_durum = IZLEYICI_HATA;
        son_hata_kodu = EINVAL;
        pthread_mutex_unlock(&izleyici_kilidi);
        fprintf(stderr, "HATA: Deadlock izleyicisi durum taramasinda hata aldi\n");
        return -1;
    }

    AktifDongu su_anki[MAKS_AKTIF_DONGU];
    int su_anki_sayisi = 0;
    char dl_loglar[MAKS_AKTIF_DONGU][192];
    long dl_numaralar[MAKS_AKTIF_DONGU];
    int dl_log_adedi = 0;
    char cekisme_loglar[MAKS_TAMPON][192];
    int cekisme_log_adedi = 0;
    int yeni_tespit = 0;

    /* Benzersiz döngü kimliklerini topla (her döngü en küçük thread indeksiyle tanımlıdır). */
    int gorulen_cid[MAKS_AKTIF_DONGU];
    int gorulen_sayisi = 0;

    for (int t = 0; t < durum->thread_sayisi; t++) {
        int cid = analiz.dongu_id[t];
        if (cid < 0) {
            continue;
        }
        int zaten_var = 0;
        for (int k = 0; k < gorulen_sayisi; k++) {
            if (gorulen_cid[k] == cid) {
                zaten_var = 1;
                break;
            }
        }
        if (!zaten_var && gorulen_sayisi < MAKS_AKTIF_DONGU) {
            gorulen_cid[gorulen_sayisi++] = cid;
        }
    }

    pthread_mutex_lock(&izleyici_kilidi);
    if (izleyici_durum == IZLEYICI_BASLATILMADI) {
        izleyici_durum = IZLEYICI_DURDU;
    }

    /* A) Yeni bloke thread olaylarını durum değişimine göre say (tekrarları önle). */
    for (int t = 0; t < durum->thread_sayisi; t++) {
        const ThreadDurumu *td = &durum->threadler[t];
        if (td->bekleme_turu == BEKLEMIYOR) {
            onceki_blokeler[t].tur = BEKLEMIYOR;
            onceki_blokeler[t].kaynak = -1;
            onceki_blokeler[t].baslangic_ms = 0;
        } else if (onceki_blokeler[t].tur != td->bekleme_turu ||
                   onceki_blokeler[t].kaynak != td->beklenen_kaynak ||
                   onceki_blokeler[t].baslangic_ms != td->bekleme_baslangic_ms) {
            toplam_bloke_olay++;
            onceki_blokeler[t].tur = td->bekleme_turu;
            onceki_blokeler[t].kaynak = td->beklenen_kaynak;
            onceki_blokeler[t].baslangic_ms = td->bekleme_baslangic_ms;
        }
    }

    /* B) Yeni kaynak çekişmesi olaylarını kaynak bazlı maske değişimiyle izle. */
    uint64_t yeni_cekisme_mask[MAKS_TAMPON] = {0};
    for (int i = 0; i < analiz.cekisme_sayisi; i++) {
        const KaynakCekismeBilgi *c = &analiz.cekismeler[i];
        uint64_t mask = 0;
        for (int k = 0; k < c->bekleyen_sayisi; k++) {
            mask |= (UINT64_C(1) << (unsigned)c->bekleyen_indeksler[k]);
        }
        yeni_cekisme_mask[c->kaynak_indeks] = mask;
        if (mask != 0 && mask != onceki_cekisme_mask[c->kaynak_indeks]) {
            toplam_cekisme_olay++;
            /* Yalnızca gerçek mutex çekişmelerini logla (tekrarlayan log selini önle). */
            if (c->kilit_bekleyen_sayisi > 0 && cekisme_log_adedi < MAKS_TAMPON) {
                snprintf(cekisme_loglar[cekisme_log_adedi],
                         sizeof(cekisme_loglar[cekisme_log_adedi]),
                         "Kaynak cekismesi: %s (sahip=%s, kilit_bekleyen=%d, kosul_bekleyen=%d)",
                         c->kaynak_adi, c->sahip_adi,
                         c->kilit_bekleyen_sayisi, c->kosul_bekleyen_sayisi);
                cekisme_log_adedi++;
            }
        }
    }
    memcpy(onceki_cekisme_mask, yeni_cekisme_mask, sizeof(onceki_cekisme_mask));

    /* C) Gerçek WFG/DFS deadlock döngülerini mükerrer sayım olmadan işle. */
    for (int k = 0; k < gorulen_sayisi; k++) {
        int cid = gorulen_cid[k];
        AktifDongu aday = {0, UINT64_C(14695981039346656037)};

        for (int t = 0; t < durum->thread_sayisi; t++) {
            if (analiz.dongu_id[t] != cid) {
                continue;
            }
            aday.thread_mask |= (UINT64_C(1) << (unsigned)t);
            aday.bekleme_ozet = fnv1a_karistir(aday.bekleme_ozet, (uint64_t)t);
            aday.bekleme_ozet = fnv1a_karistir(aday.bekleme_ozet,
                                               (uint64_t)(unsigned int)durum->threadler[t].beklenen_kaynak);
            aday.bekleme_ozet = fnv1a_karistir(aday.bekleme_ozet,
                                               durum->threadler[t].bekleme_baslangic_ms);
        }

        if (su_anki_sayisi < MAKS_AKTIF_DONGU) {
            su_anki[su_anki_sayisi++] = aday;
        }

        if (!dongu_zaten_aktif_mi(&aday)) {
            toplam_tespit++;
            yeni_tespit++;
            if (dl_log_adedi < MAKS_AKTIF_DONGU) {
                dongu_log_metni_olustur(durum, analiz.dongu_id, cid,
                                        dl_loglar[dl_log_adedi],
                                        sizeof(dl_loglar[dl_log_adedi]));
                dl_numaralar[dl_log_adedi] = toplam_tespit;
                dl_log_adedi++;
            }
        }
    }

    aktif_dongu_sayisi = su_anki_sayisi;
    if (su_anki_sayisi > 0) {
        memcpy(aktif_donguler, su_anki, (size_t)su_anki_sayisi * sizeof(AktifDongu));
    }
    pthread_mutex_unlock(&izleyici_kilidi);

    /* Log yazımı izleyici kilidi dışında yapılır (kilit sırası temiz kalır). */
    for (int i = 0; i < cekisme_log_adedi; i++) {
        log_yaz("MONITOR", "%s", cekisme_loglar[i]);
    }
    for (int i = 0; i < dl_log_adedi; i++) {
        log_yaz("MONITOR", "Kilitlenme tespit edildi (#%ld): [%s]",
                dl_numaralar[i], dl_loglar[i]);
    }

    return yeni_tespit;
}

/*
 * Arka plan izleyici thread'i: her 10 ms'de bir kaynak tablosunun anlık kopyasını alır.
 * Kilit sırası çakışmasını önlemek için deadlock_anlik_durum() izleyici_kilidi dışında çağrılır.
 * Kapanışta izleyici_kosulu sinyali ile bekleme anında kesilir.
 */
static void *izleyici_dongusu(void *arg)
{
    (void)arg;

    for (;;) {
        DeadlockDurum durum;
        deadlock_anlik_durum(&durum);
        if (deadlock_izleyici_tara_durum(&durum) < 0) {
            break;
        }

        pthread_mutex_lock(&izleyici_kilidi);
        if (dur_istegi) {
            pthread_mutex_unlock(&izleyici_kilidi);
            break;
        }

        struct timespec hedef;
        if (clock_gettime(CLOCK_REALTIME, &hedef) != 0) {
            izleyici_durum = IZLEYICI_HATA;
            son_hata_kodu = errno ? errno : EIO;
            pthread_mutex_unlock(&izleyici_kilidi);
            fprintf(stderr, "HATA: Deadlock izleyicisi zaman alinamadi\n");
            break;
        }
        hedef.tv_nsec += (long)IZLEYICI_ARALIK_MS * 1000000L;
        if (hedef.tv_nsec >= 1000000000L) {
            hedef.tv_sec += 1;
            hedef.tv_nsec -= 1000000000L;
        }
        (void)pthread_cond_timedwait(&izleyici_kosulu, &izleyici_kilidi, &hedef);
        if (dur_istegi) {
            pthread_mutex_unlock(&izleyici_kilidi);
            break;
        }
        pthread_mutex_unlock(&izleyici_kilidi);
    }

    return NULL;
}

/* Arka plan kilitlenme izleyici thread'ini başlatır; hata olursa IZLEYICI_HATA işaretler. */
void kilitlenme_izleyici_baslat(void)
{
    pthread_mutex_lock(&izleyici_kilidi);
    if (izleyici_thread_var) {
        pthread_mutex_unlock(&izleyici_kilidi);
        return;
    }

    dur_istegi = 0;
    son_hata_kodu = 0;
    toplam_tespit = 0;
    toplam_bloke_olay = 0;
    toplam_cekisme_olay = 0;
    aktif_dongu_sayisi = 0;
    memset(onceki_blokeler, 0, sizeof(onceki_blokeler));
    memset(onceki_cekisme_mask, 0, sizeof(onceki_cekisme_mask));

    int rc = pthread_create(&izleyici_tid, NULL, izleyici_dongusu, NULL);
    if (rc != 0) {
        izleyici_durum = IZLEYICI_HATA;
        son_hata_kodu = rc;
        izleyici_thread_var = 0;
        pthread_mutex_unlock(&izleyici_kilidi);
        fprintf(stderr, "HATA: Deadlock izleyici thread'i baslatilamadi (rc=%d)\n", rc);
        return;
    }

    izleyici_thread_var = 1;
    izleyici_durum = IZLEYICI_CALISIYOR;
    pthread_mutex_unlock(&izleyici_kilidi);
}

/* İzleyici thread'ini koşul sinyaliyle uyandırır ve pthread_join ile toplar. */
void kilitlenme_izleyici_durdur(void)
{
    pthread_t tid;
    int katil = 0;

    pthread_mutex_lock(&izleyici_kilidi);
    if (izleyici_thread_var) {
        dur_istegi = 1;
        pthread_cond_signal(&izleyici_kosulu);
        tid = izleyici_tid;
        katil = 1;
    }
    pthread_mutex_unlock(&izleyici_kilidi);

    if (katil) {
        int rc = pthread_join(tid, NULL);
        pthread_mutex_lock(&izleyici_kilidi);
        izleyici_thread_var = 0;
        if (rc != 0) {
            izleyici_durum = IZLEYICI_HATA;
            son_hata_kodu = rc;
            fprintf(stderr, "HATA: Deadlock izleyici thread'i toplanamadi (rc=%d)\n", rc);
        } else if (izleyici_durum != IZLEYICI_HATA) {
            izleyici_durum = IZLEYICI_DURDU;
        }
        pthread_mutex_unlock(&izleyici_kilidi);
    }
}

/* Benzersiz kilitlenme sayısını döner; başlatılmamış veya hatalıysa -1 döner. */
long tespit_edilen_kilitlenme_sayisi(void)
{
    long sonuc;
    pthread_mutex_lock(&izleyici_kilidi);
    if (izleyici_durum == IZLEYICI_HATA ||
        izleyici_durum == IZLEYICI_BASLATILMADI ||
        son_hata_kodu != 0) {
        sonuc = -1;
    } else {
        sonuc = toplam_tespit;
    }
    pthread_mutex_unlock(&izleyici_kilidi);
    return sonuc;
}

long tespit_edilen_bloke_olay_sayisi(void)
{
    long sonuc;
    pthread_mutex_lock(&izleyici_kilidi);
    if (izleyici_durum == IZLEYICI_HATA ||
        izleyici_durum == IZLEYICI_BASLATILMADI ||
        son_hata_kodu != 0) {
        sonuc = -1;
    } else {
        sonuc = toplam_bloke_olay;
    }
    pthread_mutex_unlock(&izleyici_kilidi);
    return sonuc;
}

long tespit_edilen_cekisme_olay_sayisi(void)
{
    long sonuc;
    pthread_mutex_lock(&izleyici_kilidi);
    if (izleyici_durum == IZLEYICI_HATA ||
        izleyici_durum == IZLEYICI_BASLATILMADI ||
        son_hata_kodu != 0) {
        sonuc = -1;
    } else {
        sonuc = toplam_cekisme_olay;
    }
    pthread_mutex_unlock(&izleyici_kilidi);
    return sonuc;
}

int deadlock_izleyici_hata_kodu(void)
{
    int rc;
    pthread_mutex_lock(&izleyici_kilidi);
    if (izleyici_durum == IZLEYICI_BASLATILMADI) {
        rc = ENODEV;
    } else if (izleyici_durum == IZLEYICI_HATA) {
        rc = son_hata_kodu ? son_hata_kodu : EIO;
    } else {
        rc = son_hata_kodu;
    }
    pthread_mutex_unlock(&izleyici_kilidi);
    return rc;
}
