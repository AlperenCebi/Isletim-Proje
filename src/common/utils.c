#define _POSIX_C_SOURCE 200809L
#include "utils.h"
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <time.h>

static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE *log_akisi;
static uint64_t log_baslangic_ns;

uint64_t zaman_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return UINT64_MAX;
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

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

int log_yaz(const char *thread_id, const char *bicim, ...) {
    if (!thread_id || !bicim) return EINVAL;
    int rc = pthread_mutex_lock(&log_mutex);
    if (rc != 0) return rc;
    if (!log_akisi) rc = EINVAL;
    else {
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

int log_bitir(void) {
    int rc = pthread_mutex_lock(&log_mutex);
    if (rc != 0) return rc;
    if (log_akisi && fflush(log_akisi) != 0) rc = EIO;
    log_akisi = NULL;
    pthread_mutex_unlock(&log_mutex);
    return rc;
}
