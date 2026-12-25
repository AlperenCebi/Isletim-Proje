/*
 * deadlock_monitor.c
 * --------------------------------------------------------------
 * Yerel kilitlenme izleyici entegrasyon modülü.
 *
 * Hakan'ın deadlock.c içindeki kaynak takip tablosu, bekleme grafiği
 * (deadlock_grafik_olustur) ve DFS döngü tespit algoritmasını
 * (deadlock_dongu_bul) koruyarak arka plan izleyici thread'ini sağlar.
 *
 * Özellikler:
 *   - Yalnızca gerçek wait-for graph döngülerini sayar (zaman aşımlarından ayrı).
 *   - Aynı devam eden döngüyü tarama başına tekrar saymaz (mükerrer tespiti önler).
 *   - Başlatma veya tarama hatalarını açıkça kaydeder ve -1 ile raporlar;
 *     sessizce 0 döndürmez.
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "deadlock_monitor.h"
#include "common/utils.h"

#include <errno.h>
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

/* İzleyici durumunu ve aktif döngü listesini koruyan senkronizasyon nesneleri. */
static pthread_mutex_t izleyici_kilidi = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  izleyici_kosulu = PTHREAD_COND_INITIALIZER;
static pthread_t       izleyici_tid;
static int             izleyici_thread_var = 0;
static int             dur_istegi = 0;
static IzleyiciDurum   izleyici_durum = IZLEYICI_BASLATILMADI;
static int             son_hata_kodu = 0;
static long            toplam_tespit = 0;

static AktifDongu      aktif_donguler[MAKS_AKTIF_DONGU];
static int             aktif_dongu_sayisi = 0;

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

/* İzleyici sayaçlarını ve aktif döngü tablosunu temizler (izleyici durmuşken çağrılır). */
void deadlock_izleyici_sifirla(void)
{
    pthread_mutex_lock(&izleyici_kilidi);
    if (!izleyici_thread_var) {
        dur_istegi = 0;
        izleyici_durum = IZLEYICI_BASLATILMADI;
        son_hata_kodu = 0;
        toplam_tespit = 0;
        aktif_dongu_sayisi = 0;
    }
    pthread_mutex_unlock(&izleyici_kilidi);
}

/*
 * Anlık kaynak durumunu DFS ile tarar, benzersiz döngüleri (thread_mask + bekleme_ozet)
 * ile eşleştirerek yalnızca yeni ortaya çıkan kilitlenmeleri sayar.
 * Hata durumunda izleyiciyi IZLEYICI_HATA durumuna alır ve -1 döner.
 */
int deadlock_izleyici_tara_durum(const DeadlockDurum *durum)
{
    int dongu_id[MAKS_THREAD];
    int bulunan = deadlock_dongu_bul(durum, dongu_id);

    if (bulunan < 0) {
        pthread_mutex_lock(&izleyici_kilidi);
        izleyici_durum = IZLEYICI_HATA;
        son_hata_kodu = EINVAL;
        pthread_mutex_unlock(&izleyici_kilidi);
        fprintf(stderr, "HATA: Deadlock izleyicisi durum taramasinda hata aldi\n");
        return -1;
    }

    AktifDongu su_anki[MAKS_AKTIF_DONGU];
    int su_anki_sayisi = 0;
    char log_satirlari[MAKS_AKTIF_DONGU][192];
    long log_numaralari[MAKS_AKTIF_DONGU];
    int log_adedi = 0;
    int yeni_tespit = 0;

    /* Benzersiz döngü kimliklerini topla (her döngü en küçük thread indeksiyle tanımlıdır). */
    int gorulen_cid[MAKS_AKTIF_DONGU];
    int gorulen_sayisi = 0;

    for (int t = 0; t < durum->thread_sayisi; t++) {
        int cid = dongu_id[t];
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

    for (int k = 0; k < gorulen_sayisi; k++) {
        int cid = gorulen_cid[k];
        AktifDongu aday = {0, UINT64_C(14695981039346656037)};

        for (int t = 0; t < durum->thread_sayisi; t++) {
            if (dongu_id[t] != cid) {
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
            if (log_adedi < MAKS_AKTIF_DONGU) {
                dongu_log_metni_olustur(durum, dongu_id, cid,
                                        log_satirlari[log_adedi],
                                        sizeof(log_satirlari[log_adedi]));
                log_numaralari[log_adedi] = toplam_tespit;
                log_adedi++;
            }
        }
    }

    aktif_dongu_sayisi = su_anki_sayisi;
    if (su_anki_sayisi > 0) {
        memcpy(aktif_donguler, su_anki, (size_t)su_anki_sayisi * sizeof(AktifDongu));
    }
    pthread_mutex_unlock(&izleyici_kilidi);

    /* Log yazımı izleyici kilidi dışında yapılır (kilit sırası temiz kalır). */
    for (int i = 0; i < log_adedi; i++) {
        log_yaz("MONITOR", "Kilitlenme tespit edildi (#%ld): [%s]",
                log_numaralari[i], log_satirlari[i]);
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
    aktif_dongu_sayisi = 0;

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
