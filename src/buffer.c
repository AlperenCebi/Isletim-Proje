/*
 * buffer.c
 * --------------------------------------------------------------
 * Sınırlı tampon (bounded buffer) modülünün gerçekleştirimi.
 *
 * Tampon dairesel bir dizidir:
 *   - Ekleme "son" indeksine yapılır, sonra son = (son + 1) % kapasite
 *   - Çıkarma "bas" indeksinden yapılır, sonra bas = (bas + 1) % kapasite
 *   - "sayi" alanı tamponda kaç eleman olduğunu tutar; dolu/boş kontrolü
 *     bu alanla yapılır.
 *
 * Her erişim tampona ait mutex ile korunur (kritik bölge). Tampon doluyken
 * üretici, boşken tüketici koşul değişkeninde uyur; böylece meşgul bekleme
 * (busy waiting) yapılmaz ve işlemci boşa harcanmaz.
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "buffer.h"
#include "common/utils.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ==============================================================
 * Kilitlenme (deadlock) modülü ile bağlantı noktaları
 * --------------------------------------------------------------
 * Aşağıdaki üç fonksiyon "weak" (zayıf) olarak tanımlanmıştır ve hiçbir
 * şey yapmaz. Kişi 2, deadlock.c içinde AYNI İSİMLE normal fonksiyonlar
 * yazdığında bağlayıcı (linker) otomatik olarak onları kullanır. Böylece
 * tampon modülü, kilitlenme modülü bitmeden de derlenip test edilebilir.
 *
 *   kaynak_bekliyor : thread bir kilidi almak için beklemeye başladı
 *   kaynak_aldi     : thread kilidi aldı (artık kaynağın sahibi)
 *   kaynak_birakti  : thread kilidi bıraktı
 * ============================================================== */
__attribute__((weak)) void kaynak_bekliyor(const char *thread_adi, const char *kaynak_adi)
{
    (void)thread_adi;
    (void)kaynak_adi;
}

__attribute__((weak)) void kaynak_aldi(const char *thread_adi, const char *kaynak_adi)
{
    (void)thread_adi;
    (void)kaynak_adi;
}

__attribute__((weak)) void kaynak_birakti(const char *thread_adi, const char *kaynak_adi)
{
    (void)thread_adi;
    (void)kaynak_adi;
}

/* Thread bir kilidi beklerken süre doldu ve beklemekten vazgeçti. */
__attribute__((weak)) void kaynak_vazgecti(const char *thread_adi, const char *kaynak_adi)
{
    (void)thread_adi;
    (void)kaynak_adi;
}

/*
 * Thread, tampon dolu/boş olduğu için koşul değişkeninde uyumaya başladı.
 * (pthread_cond_wait bu sırada mutex'i bırakır; kilitlenme modülü de
 * kaynağın sahipliğini kaldırır ve thread'i "bloke" olarak işaretler.)
 */
__attribute__((weak)) void kaynak_kosul_bekliyor(const char *thread_adi, const char *kaynak_adi)
{
    (void)thread_adi;
    (void)kaynak_adi;
}

/* --------------------------------------------------------------
 * Yardımcı fonksiyonlar: kilidi alırken/bırakırken hem log yazar hem de
 * kilitlenme modülüne haber verir. Tampon içinde mutex'e doğrudan
 * dokunulmaz, her zaman bu iki fonksiyon kullanılır.
 * -------------------------------------------------------------- */
static void kilidi_al(Tampon *t, const char *thread_adi)
{
    kaynak_bekliyor(thread_adi, t->ad);
    pthread_mutex_lock(&t->kilit);
    kaynak_aldi(thread_adi, t->ad);
    log_yaz("%s, %s kilidini aldi", thread_adi, t->ad);
}

static void kilidi_birak(Tampon *t, const char *thread_adi)
{
    log_yaz("%s, %s kilidini birakti", thread_adi, t->ad);
    kaynak_birakti(thread_adi, t->ad);
    pthread_mutex_unlock(&t->kilit);
}

/*
 * Koşul değişkeninde bekler. pthread_cond_wait mutex'i bekleme süresince
 * otomatik olarak bırakır, uyanınca yeniden alır. Kilitlenme modülünün
 * doğru tabloyu tutabilmesi için bu iki an da ona bildirilir:
 *   - uyumadan önce: kaynak_kosul_bekliyor (kilit bırakıldı, thread bloke)
 *   - uyanınca     : kaynak_aldi (kilit yeniden alındı)
 */
static void kosulda_bekle(Tampon *t, pthread_cond_t *kosul, const char *thread_adi)
{
    kaynak_kosul_bekliyor(thread_adi, t->ad);
    pthread_cond_wait(kosul, &t->kilit);
    kaynak_aldi(thread_adi, t->ad);
}

/* ============================================================== */

int tampon_olustur(Tampon *t, const char *ad, int kapasite)
{
    if (t == NULL || ad == NULL || kapasite <= 0) {
        fprintf(stderr, "HATA: Gecersiz tampon parametresi (kapasite=%d)\n", kapasite);
        return TAMPON_HATA;
    }

    t->veri = malloc(sizeof(int) * (size_t)kapasite);
    if (t->veri == NULL) {
        fprintf(stderr, "HATA: %s tamponu icin bellek ayrilamadi\n", ad);
        return TAMPON_HATA;
    }

    /* Adı güvenli şekilde kopyala (taşmayı önlemek için snprintf). */
    snprintf(t->ad, sizeof(t->ad), "%s", ad);
    t->kapasite = kapasite;
    t->sayi = 0;
    t->bas = 0;
    t->son = 0;
    t->kapaniyor = 0;

    if (pthread_mutex_init(&t->kilit, NULL) != 0 ||
        pthread_cond_init(&t->dolu_degil, NULL) != 0 ||
        pthread_cond_init(&t->bos_degil, NULL) != 0) {
        fprintf(stderr, "HATA: %s tamponunun senkronizasyon nesneleri baslatilamadi\n", ad);
        free(t->veri);
        t->veri = NULL;
        return TAMPON_HATA;
    }

    return TAMPON_TAMAM;
}

void tampon_yok_et(Tampon *t)
{
    if (t == NULL || t->veri == NULL) {
        return;
    }
    pthread_mutex_destroy(&t->kilit);
    pthread_cond_destroy(&t->dolu_degil);
    pthread_cond_destroy(&t->bos_degil);
    free(t->veri);
    t->veri = NULL;
}

int tampon_ekle(Tampon *t, const char *thread_adi, int deger, double *bloke_ms)
{
    double bekleme_basi;
    int bekledi = 0;

    if (bloke_ms != NULL) {
        *bloke_ms = 0.0;
    }

    kilidi_al(t, thread_adi);

    /*
     * Tampon doluysa yer açılana kadar bekle.
     * ÖNEMLİ: "if" değil "while" kullanılır. Uyanan thread tekrar kilidi
     * alana kadar başka bir üretici boşalan yeri doldurmuş olabilir
     * (ya da sahte uyanma - spurious wakeup - olabilir). Bu yüzden koşul
     * her uyanışta yeniden kontrol edilir.
     */
    bekleme_basi = zaman_ms();
    while (t->sayi == t->kapasite && !t->kapaniyor) {
        if (!bekledi) {
            log_yaz("%s, %s tamponu dolu, bekliyor", thread_adi, t->ad);
            bekledi = 1;
        }
        kosulda_bekle(t, &t->dolu_degil, thread_adi);
    }
    if (bekledi && bloke_ms != NULL) {
        *bloke_ms = zaman_ms() - bekleme_basi;
    }

    /* Program kapanıyorsa ekleme yapmadan çık. */
    if (t->kapaniyor) {
        kilidi_birak(t, thread_adi);
        return TAMPON_KAPANDI;
    }

    /* --- Kritik bölge: tamponun içeriği değiştiriliyor --- */
    t->veri[t->son] = deger;
    t->son = (t->son + 1) % t->kapasite;
    t->sayi++;
    log_yaz("%s, %s tamponuna %d ekledi (doluluk %d/%d)",
            thread_adi, t->ad, deger, t->sayi, t->kapasite);
    /* --- Kritik bölge sonu --- */

    /* Boş tampon yüzünden bekleyen bir tüketici varsa uyandır. */
    pthread_cond_signal(&t->bos_degil);

    kilidi_birak(t, thread_adi);
    return TAMPON_TAMAM;
}

int tampon_cikar(Tampon *t, const char *thread_adi, int *deger, double *bloke_ms)
{
    double bekleme_basi;
    int bekledi = 0;

    if (bloke_ms != NULL) {
        *bloke_ms = 0.0;
    }

    kilidi_al(t, thread_adi);

    /* Tampon boşsa eleman gelene kadar bekle (yine "while" ile). */
    bekleme_basi = zaman_ms();
    while (t->sayi == 0 && !t->kapaniyor) {
        if (!bekledi) {
            log_yaz("%s, %s tamponu bos, bekliyor", thread_adi, t->ad);
            bekledi = 1;
        }
        kosulda_bekle(t, &t->bos_degil, thread_adi);
    }
    if (bekledi && bloke_ms != NULL) {
        *bloke_ms = zaman_ms() - bekleme_basi;
    }

    /*
     * Kapanış sırasında tampon boşsa çık. (Tamponda hâlâ eleman varsa
     * kapanış anında da çıkarılabilir; ama çağıran taraf döngüsünü
     * zaten durduracağı için burada da çıkmak yeterlidir.)
     */
    if (t->kapaniyor) {
        kilidi_birak(t, thread_adi);
        return TAMPON_KAPANDI;
    }

    /* --- Kritik bölge: eleman alınıp tampondan siliniyor --- */
    *deger = t->veri[t->bas];
    t->bas = (t->bas + 1) % t->kapasite;
    t->sayi--;
    log_yaz("%s, %s tamponundan %d aldi (doluluk %d/%d)",
            thread_adi, t->ad, *deger, t->sayi, t->kapasite);
    /* --- Kritik bölge sonu --- */

    /* Dolu tampon yüzünden bekleyen bir üretici varsa uyandır. */
    pthread_cond_signal(&t->dolu_degil);

    kilidi_birak(t, thread_adi);
    return TAMPON_TAMAM;
}

int tampon_dolu_mu(Tampon *t)
{
    int sonuc;
    pthread_mutex_lock(&t->kilit);
    sonuc = (t->sayi == t->kapasite);
    pthread_mutex_unlock(&t->kilit);
    return sonuc;
}

int tampon_bos_mu(Tampon *t)
{
    int sonuc;
    pthread_mutex_lock(&t->kilit);
    sonuc = (t->sayi == 0);
    pthread_mutex_unlock(&t->kilit);
    return sonuc;
}

int tampon_eleman_sayisi(Tampon *t)
{
    int sonuc;
    pthread_mutex_lock(&t->kilit);
    sonuc = t->sayi;
    pthread_mutex_unlock(&t->kilit);
    return sonuc;
}

void tampon_kapat(Tampon *t)
{
    pthread_mutex_lock(&t->kilit);
    t->kapaniyor = 1;
    /* Bekleyen herkesi uyandır; while döngüleri kapaniyor bayrağını görüp çıkar. */
    pthread_cond_broadcast(&t->dolu_degil);
    pthread_cond_broadcast(&t->bos_degil);
    pthread_mutex_unlock(&t->kilit);
}

/* ==============================================================
 * Kilitlenme modu (Deney 3) için iki tampon arası aktarma
 * ============================================================== */

/*
 * Kilidi en fazla 'ms' milisaniye bekleyerek almaya çalışır.
 * Alırsa 1, süre dolarsa 0 döner.
 * pthread_mutex_timedlock mutlak bir zaman ister (şu an + ms).
 */
static int kilidi_al_sureli(Tampon *t, const char *thread_adi, int ms)
{
    struct timespec son_an;
    int sonuc;

    clock_gettime(CLOCK_REALTIME, &son_an);
    son_an.tv_sec += ms / 1000;
    son_an.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (son_an.tv_nsec >= 1000000000L) {     /* nanosaniye taşmasını düzelt */
        son_an.tv_sec += 1;
        son_an.tv_nsec -= 1000000000L;
    }

    kaynak_bekliyor(thread_adi, t->ad);
    sonuc = pthread_mutex_timedlock(&t->kilit, &son_an);
    if (sonuc == ETIMEDOUT) {
        kaynak_vazgecti(thread_adi, t->ad);
        return 0;
    }
    kaynak_aldi(thread_adi, t->ad);
    log_yaz("%s, %s kilidini aldi", thread_adi, t->ad);
    return 1;
}

int tampon_aktar(Tampon *giris, Tampon *cikis, const char *thread_adi,
                 int zaman_asimi_ms, int *deger, double *bloke_ms)
{
    double baslangic = zaman_ms();

    if (bloke_ms != NULL) {
        *bloke_ms = 0.0;
    }

    /* 1) Giriş tamponunun kilidini al ve içinde eleman olmasını bekle. */
    kilidi_al(giris, thread_adi);
    while (giris->sayi == 0 && !giris->kapaniyor) {
        kosulda_bekle(giris, &giris->bos_degil, thread_adi);
    }
    if (giris->kapaniyor) {
        kilidi_birak(giris, thread_adi);
        return TAMPON_KAPANDI;
    }

    /*
     * 2) Giriş kilidi ELİMİZDEYKEN çıkış kilidini iste (tut ve bekle).
     *    Kilitlenme tam olarak burada oluşur.
     */
    log_yaz("%s, %s kilidini tutarken %s kilidini bekliyor",
            thread_adi, giris->ad, cikis->ad);
    if (!kilidi_al_sureli(cikis, thread_adi, zaman_asimi_ms)) {
        /* Kurtarma: tutulan kilidi bırak ki karşı taraf devam edebilsin. */
        log_yaz("%s, %s kilidini %d ms'de alamadi -> %s kilidini birakip tekrar deneyecek",
                thread_adi, cikis->ad, zaman_asimi_ms, giris->ad);
        kilidi_birak(giris, thread_adi);
        if (bloke_ms != NULL) {
            *bloke_ms = zaman_ms() - baslangic;
        }
        return TAMPON_ZAMAN_ASIMI;
    }

    /*
     * 3) Çıkış tamponu doluysa iki kilidi de bırak ve sonra tekrar dene.
     *    (Burada koşul değişkeninde beklenseydi giriş kilidi süresiz
     *    tutulmuş olurdu.) Eleman henüz alınmadığı için kayıp olmaz.
     */
    if (cikis->sayi == cikis->kapasite || cikis->kapaniyor) {
        int kapandi = cikis->kapaniyor;
        kilidi_birak(cikis, thread_adi);
        kilidi_birak(giris, thread_adi);
        if (bloke_ms != NULL) {
            *bloke_ms = zaman_ms() - baslangic;
        }
        return kapandi ? TAMPON_KAPANDI : TAMPON_TEKRAR_DENE;
    }

    /* --- Kritik bölge: iki tampon birlikte değiştiriliyor --- */
    *deger = giris->veri[giris->bas];
    giris->bas = (giris->bas + 1) % giris->kapasite;
    giris->sayi--;

    cikis->veri[cikis->son] = *deger;
    cikis->son = (cikis->son + 1) % cikis->kapasite;
    cikis->sayi++;

    log_yaz("%s, %d degerini %s tamponundan %s tamponuna aktardi",
            thread_adi, *deger, giris->ad, cikis->ad);
    /* --- Kritik bölge sonu --- */

    pthread_cond_signal(&giris->dolu_degil);  /* girişte yer açıldı   */
    pthread_cond_signal(&cikis->bos_degil);   /* çıkışa eleman geldi */

    /* Kilitler alındıkları sıranın tersiyle bırakılır. */
    kilidi_birak(cikis, thread_adi);
    kilidi_birak(giris, thread_adi);
    return TAMPON_TAMAM;
}
