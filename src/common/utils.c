/*
 * utils.c
 * --------------------------------------------------------------
 * Zaman ölçümü ve thread-safe loglama fonksiyonlarının gerçekleştirimi.
 * (Kişi 3 kendi sürümünü yazdıysa bu dosya onunla değiştirilebilir.)
 * --------------------------------------------------------------
 */
#define _POSIX_C_SOURCE 200809L

#include "utils.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

/* Programın başladığı an; tüm zaman damgaları buna göre hesaplanır. */
static struct timespec baslangic;

/* Log satırlarının birbirine karışmaması için kullanılan mutex. */
static pthread_mutex_t log_kilidi = PTHREAD_MUTEX_INITIALIZER;

/* Loglama açık mı? (1: açık, 0: kapalı) */
static int log_acik = 1;

void zaman_baslat(void)
{
    /* CLOCK_MONOTONIC sistem saati değişse bile geri gitmez. */
    clock_gettime(CLOCK_MONOTONIC, &baslangic);
}

double zaman_ms(void)
{
    struct timespec simdi;
    clock_gettime(CLOCK_MONOTONIC, &simdi);
    return (simdi.tv_sec - baslangic.tv_sec) * 1000.0 +
           (simdi.tv_nsec - baslangic.tv_nsec) / 1e6;
}

void bekle_ms(int ms)
{
    struct timespec sure;
    sure.tv_sec = ms / 1000;
    sure.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&sure, NULL);
}

void log_ayarla(int acik)
{
    pthread_mutex_lock(&log_kilidi);
    log_acik = acik;
    pthread_mutex_unlock(&log_kilidi);
}

void log_yaz(const char *bicim, ...)
{
    va_list argumanlar;

    pthread_mutex_lock(&log_kilidi);
    if (log_acik) {
        /* Satır başı: [   12.345 ms] */
        printf("[%10.3f ms] ", zaman_ms());
        va_start(argumanlar, bicim);
        vprintf(bicim, argumanlar);
        va_end(argumanlar);
        printf("\n");
    }
    pthread_mutex_unlock(&log_kilidi);
}
