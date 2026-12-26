#define _POSIX_C_SOURCE 200809L
#include "metrics.h"
#include <errno.h>
#include <inttypes.h>
#include <time.h>

/* Bir thread'in performans sayaçlarını sıfırlar ve kimliğini bağlar. */
void metrics_init(thread_metrics_t *m, const char *thread_id) {
    if (m) *m = (thread_metrics_t){.thread_id = thread_id};
}

/* Taşma (overflow) denetimli 64-bit toplama yardımcısı. */
static int topla(uint64_t *hedef, uint64_t deger) {
    if (UINT64_MAX - *hedef < deger) return EOVERFLOW;
    *hedef += deger;
    return 0;
}

/*
 * Tek bir bekleme aralığını [begin, end] nanosaniye cinsinden kaydeder.
 * Çift sayımı önlemek için her bekleme aralığı yalnızca bir kez işlenir;
 * bloke=true ise aynı süre bloke_ns sayacına da eklenir.
 */
int metrics_bekleme(thread_metrics_t *m, uint64_t begin, uint64_t end, bool bloke) {
    if (!m || begin == UINT64_MAX || end == UINT64_MAX || end < begin) return EINVAL;
    uint64_t delta = end - begin;
    /* Taşma olursa kısmen güncellenmiş sayaç bırakma. */
    if (UINT64_MAX - m->bekleme_ns < delta || m->bekleme_sayisi == UINT64_MAX ||
        (bloke && UINT64_MAX - m->bloke_ns < delta)) return EOVERFLOW;
    m->bekleme_ns += delta;
    ++m->bekleme_sayisi;
    if (bloke) m->bloke_ns += delta;
    return 0;
}

/*
 * Tampon işleminin toplam süresini (islem_ns) ve gerçek bloke süresini (bloke_ns)
 * çift saymadan tek işlem kaydı olarak işler.
 */
int metrics_islem_bekleme(thread_metrics_t *m, uint64_t islem_ns, uint64_t bloke_ns) {
    if (!m || islem_ns == UINT64_MAX || bloke_ns == UINT64_MAX || bloke_ns > islem_ns)
        return EINVAL;
    if (UINT64_MAX - m->bekleme_ns < islem_ns || m->bekleme_sayisi == UINT64_MAX ||
        UINT64_MAX - m->bloke_ns < bloke_ns) return EOVERFLOW;
    m->bekleme_ns += islem_ns;
    ++m->bekleme_sayisi;
    m->bloke_ns += bloke_ns;
    return 0;
}

/* Sürecin toplam CPU zamanını (kullanıcı + çekirdek) nanosaniye cinsinden okur. */
int metrics_cpu_ns(uint64_t *sonuc) {
    struct timespec ts;
    if (!sonuc) return EINVAL;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return errno;
    *sonuc = (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
    return 0;
}

/*
 * Tüm thread sayaçlarını toplayarak deney özetini hesaplar:
 *   - throughput       = nihai_tuketim / sure_sn (ara aktarımlar dahil edilmez)
 *   - ort. bekleme     = toplam bekleme_ns / bekleme_sayisi (ms)
 *   - deadlock sıklığı = deadlock_sayisi / sure_sn
 *   - CPU yüzdesi      = 100 * cpu_ns / sure_ns
 */
int metrics_ozet(const thread_metrics_t *liste, size_t adet, uint64_t sure_ns,
                 uint64_t deadlock_sayisi, bool cpu_gecerli, uint64_t cpu_ns,
                 metrics_summary_t *sonuc) {
    if (!sonuc || (!liste && adet) || sure_ns == 0 || sure_ns == UINT64_MAX) return EINVAL;
    metrics_summary_t s = {0};
    for (size_t i = 0; i < adet; ++i) {
        const thread_metrics_t *m = &liste[i];
        if (m->bloke_ns > m->bekleme_ns || (m->bekleme_ns && !m->bekleme_sayisi))
            return EINVAL;
        if (topla(&s.ilk_uretim, m->ilk_uretim) ||
            topla(&s.ara_uretim, m->ara_uretim) ||
            topla(&s.nihai_tuketim, m->nihai_tuketim) ||
            topla(&s.ara_tuketim, m->ara_tuketim) ||
            topla(&s.bekleme_ns, m->bekleme_ns) ||
            topla(&s.bekleme_sayisi, m->bekleme_sayisi) ||
            topla(&s.bloke_ns, m->bloke_ns)) return EOVERFLOW;
    }
    s.sure_sn = (double)sure_ns / 1e9;
    /* Döngülü deneyde ara aktarım sayısı throughput'u yapay biçimde artırmamalı. */
    s.throughput = (double)s.nihai_tuketim / s.sure_sn;
    s.ortalama_bekleme_ms = s.bekleme_sayisi ?
        (double)s.bekleme_ns / (double)s.bekleme_sayisi / 1e6 : 0.0;
    s.deadlock_sayisi = deadlock_sayisi;
    s.deadlock_sikligi = (double)deadlock_sayisi / s.sure_sn;
    s.cpu_gecerli = cpu_gecerli;
    s.cpu_yuzde = cpu_gecerli ? 100.0 * (double)cpu_ns / (double)sure_ns : 0.0;
    *sonuc = s;
    return 0;
}

/* Hesaplanan performans özetini ve thread başına bloke sürelerini çıktıya yazar. */
int metrics_yaz(FILE *cikti, const thread_metrics_t *liste, size_t adet,
                const metrics_summary_t *s) {
    if (!cikti || !s || (!liste && adet)) return EINVAL;
    if (fprintf(cikti,
        "\n=== PERFORMANS OZETI ===\n"
        "sure_sn=%.6f\nilk_uretim=%" PRIu64 "\nara_uretim=%" PRIu64
        "\nnihai_tuketim=%" PRIu64 "\nara_tuketim=%" PRIu64
        "\nthroughput_oge_sn=%.6f\nbekleme_sayisi=%" PRIu64
        "\nortalama_bekleme_ms=%.6f\ntoplam_bloke_ms=%.6f"
        "\ndeadlock_sayisi=%" PRIu64 "\ndeadlock_sikligi_sn=%.6f\n",
        s->sure_sn, s->ilk_uretim, s->ara_uretim, s->nihai_tuketim, s->ara_tuketim,
        s->throughput, s->bekleme_sayisi, s->ortalama_bekleme_ms,
        (double)s->bloke_ns / 1e6, s->deadlock_sayisi, s->deadlock_sikligi) < 0) return EIO;
    if (s->cpu_gecerli && fprintf(cikti, "cpu_yuzde=%.6f\n", s->cpu_yuzde) < 0) return EIO;
    for (size_t i = 0; i < adet; ++i) {
        const thread_metrics_t *m = &liste[i];
        if (fprintf(cikti, "thread=%s bloke_ms=%.6f bekleme_sayisi=%" PRIu64 "\n",
                    m->thread_id ? m->thread_id : "?", (double)m->bloke_ns / 1e6,
                    m->bekleme_sayisi) < 0) return EIO;
    }
    return fflush(cikti) == 0 ? 0 : EIO;
}
