#ifndef METRICS_H
#define METRICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Her çalışan yalnızca kendi sayaçlarına yazar; toplama pthread_join sonrasında yapılır. */
typedef struct {
    const char *thread_id;  /* Kimlik dizgesinin ömrü sayaçtan uzun olmalı. */
    uint64_t ilk_uretim;    /* Sisteme yeni giren öğe. */
    uint64_t ara_uretim;    /* Tamponlar arasındaki aktarım, yeni öğe değildir. */
    uint64_t nihai_tuketim; /* Sistemden çıkışı tamamlanan öğe. */
    uint64_t ara_tuketim;   /* Başka tampona aktarılacak öğenin alınması. */
    uint64_t bekleme_ns;    /* Kaynak ve boş/dolu tampon beklemelerinin toplamı. */
    uint64_t bekleme_sayisi;
    uint64_t bloke_ns;      /* İç içe olmayan bloke aralıklarının toplamı. */
} thread_metrics_t;

typedef struct {
    uint64_t ilk_uretim, ara_uretim, nihai_tuketim, ara_tuketim;
    uint64_t bekleme_ns, bekleme_sayisi, bloke_ns, deadlock_sayisi;
    double sure_sn;
    double throughput;
    double ortalama_bekleme_ms;
    double deadlock_sikligi;
    double cpu_yuzde;
    bool cpu_gecerli;
} metrics_summary_t;

void metrics_init(thread_metrics_t *m, const char *thread_id);
/* begin/end: monotonik ns. Aynı bekleme aralığı iki kez işlenmemelidir. */
int metrics_bekleme(thread_metrics_t *m, uint64_t begin, uint64_t end, bool bloke);
/*
 * Tek bir tampon işleminin toplam süresini (islem_ns) ve içindeki gerçek
 * bloke süresini (bloke_ns = mutex_bekleme_ns + kosul_bekleme_ns) ayrı ayrı kaydeder.
 * Ortalama bekleme payı = bekleme_ns (tüm tampon işlem süreleri toplamı),
 * paydası = bekleme_sayisi (tampon işlem sayısı), bloke_ns <= bekleme_ns garantilidir.
 */
int metrics_islem_bekleme(thread_metrics_t *m, uint64_t islem_ns, uint64_t bloke_ns);
/* CPU zamanı tüm süreç içindir; 100% bir mantıksal CPU'nun tam kullanımıdır. */
int metrics_cpu_ns(uint64_t *sonuc);
/* Deadlock sayısı deduplikasyonu izleme modülünün sorumluluğundadır. */
int metrics_ozet(const thread_metrics_t *liste, size_t adet, uint64_t sure_ns,
                 uint64_t deadlock_sayisi, bool cpu_gecerli, uint64_t cpu_ns,
                 metrics_summary_t *sonuc);
int metrics_yaz(FILE *cikti, const thread_metrics_t *liste, size_t adet,
                const metrics_summary_t *ozet);
#endif
