#define _POSIX_C_SOURCE 200809L
#include "utils.h"
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <time.h>
#include <stdatomic.h>
#include <math.h>

/* Log akışını koruyan mutex; aynı anda yalnızca tek bir thread satır yazar. */
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE *log_akisi;
/* Sessiz mod (-s) ve başlangıç zamanı için kilitsiz atomik değişkenler. */
static atomic_int log_acik = 1;
static _Atomic uint64_t zaman_baslangic_ns = 0;
static uint64_t log_baslangic_ns;

/* Monotonik saati nanosaniye cinsinden döndürür; hata durumunda UINT64_MAX döner. */
uint64_t zaman_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return UINT64_MAX;
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

/* Belirtilen milisaniye kadar uyur; sinyal kesintisinde (EINTR) kalan süreyi tamamlar. */
int bekle_ms(uint64_t ms) {
    /* time_t dönüşümünün taşmasını engelle; projenin ms değerleri bu sınırın altındadır. */
    if (ms / 1000 > INT32_MAX) return EINVAL;
    struct timespec kalan = {
        .tv_sec = (time_t)(ms / 1000),
        .tv_nsec = (long)((ms % 1000) * 1000000)
    };
    while (nanosleep(&kalan, &kalan) != 0) {
        if (errno != EINTR) return errno;
    }
    return 0;
}

/* Loglama akışını ve başlangıç zaman damgasını mutex altında başlatır. */
int log_baslat(FILE *cikti) {
    if (!cikti) return EINVAL;
    uint64_t simdi = zaman_ns();
    if (simdi == UINT64_MAX) return errno ? errno : EIO;
    int rc = pthread_mutex_lock(&log_mutex);
    if (rc != 0) return rc;
    if (log_akisi) rc = EBUSY;
    else {
        log_akisi = cikti;
        log_baslangic_ns = simdi;
    }
    pthread_mutex_unlock(&log_mutex);
    return rc;
}

/* Thread-safe biçimde tek satır log yazar; sessiz modda (-s) yazımı atlar. */
int log_yaz(const char *thread_id, const char *bicim, ...) {
    if (!thread_id || !bicim) return EINVAL;
    int rc = pthread_mutex_lock(&log_mutex);
    if (rc != 0) return rc;
    if (!log_akisi) rc = EINVAL;
    else if (atomic_load(&log_acik)) {
        /* Zaman damgası mutex içinde alınır: log satırlarının sırası geriye gitmez. */
        uint64_t simdi = zaman_ns();
        if (simdi == UINT64_MAX) rc = EIO;
        else {
            va_list ap;
            va_start(ap, bicim);
            if (fprintf(log_akisi, "[%" PRIu64 " ms] [%s] ",
                        (simdi - log_baslangic_ns) / UINT64_C(1000000), thread_id) < 0)
                rc = EIO;
            else if (vfprintf(log_akisi, bicim, ap) < 0 || fputc('\n', log_akisi) == EOF)
                rc = EIO;
            va_end(ap);
        }
    }
    pthread_mutex_unlock(&log_mutex);
    return rc;
}

/* Tamponlanmış log çıktılarını boşaltır (fflush) ve log akışını sonlandırır. */
int log_bitir(void) {
    int rc = pthread_mutex_lock(&log_mutex);
    if (rc != 0) return rc;
    if (log_akisi && fflush(log_akisi) != 0) rc = EIO;
    log_akisi = NULL;
    pthread_mutex_unlock(&log_mutex);
    return rc;
}

/* Zaman sayaci thread'ler baslatilmadan once ayarlanir. */
void zaman_baslat(void) {
    atomic_store(&zaman_baslangic_ns, zaman_ns());
}

double zaman_ms(void) {
    uint64_t simdi = zaman_ns();
    uint64_t bas = atomic_load(&zaman_baslangic_ns);
    if (simdi == UINT64_MAX ||
        bas == UINT64_MAX ||
        simdi < bas) return NAN;
    return (double)(simdi - bas) / 1e6;
}

void log_ayarla(int acik) {
    atomic_store(&log_acik, acik != 0);
}
