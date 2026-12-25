#include "../src/common/utils.h"
#include "../src/metrics.h"
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

enum { THREADS = 8, LINES = 300 };
static void *writer(void *arg) {
    const char *id = arg;
    for (int i = 0; i < LINES; ++i)
        assert(log_yaz(id, "olay=%d", i) == 0);
    return NULL;
}

static void test_log(void) {
    FILE *f = tmpfile();
    assert(f);
    assert(log_yaz("P0", "baslatilmamis") == EINVAL);
    assert(log_baslat(f) == 0);
    assert(log_baslat(f) == EBUSY);
    pthread_t th[THREADS];
    char ids[THREADS][16];
    for (int i = 0; i < THREADS; ++i) {
        snprintf(ids[i], sizeof ids[i], "P%d", i);
        assert(pthread_create(&th[i], NULL, writer, ids[i]) == 0);
    }
    for (int i = 0; i < THREADS; ++i) assert(pthread_join(th[i], NULL) == 0);
    assert(log_bitir() == 0);
    rewind(f);
    char line[160];
    unsigned long long last = 0, ms;
    int id, n, after, count = 0;
    bool seen[THREADS][LINES] = {{false}};
    while (fgets(line, sizeof line, f)) {
        assert(sscanf(line, "[%llu ms] [P%d] olay=%d%n", &ms, &id, &n, &after) == 3);
        assert(strcmp(line + after, "\n") == 0);
        assert(ms >= last && id >= 0 && id < THREADS && n >= 0 && n < LINES);
        assert(!seen[id][n]);
        seen[id][n] = true;
        last = ms;
        ++count;
    }
    assert(count == THREADS * LINES);
    fclose(f);
    printf("PASS: thread-safe log (%d satır)\n", count);
}

static void test_metrics(void) {
    thread_metrics_t t[3];
    metrics_init(&t[0], "P1");
    metrics_init(&t[1], "C1");
    metrics_init(&t[2], "C2");
    t[0].ilk_uretim = 60;
    t[1].ara_tuketim = 30;
    t[1].ara_uretim = 30;
    t[2].nihai_tuketim = 50;
    assert(metrics_bekleme(&t[0], 0, 4000000, true) == 0);
    assert(metrics_bekleme(&t[1], 0, 2000000, true) == 0);
    assert(metrics_bekleme(&t[2], 0, 3000000, false) == 0);
    metrics_summary_t s;
    assert(metrics_ozet(t, 3, 10000000000ULL, 2, true, 2000000000ULL, &s) == 0);
    assert(s.throughput == 5.0 && s.ilk_uretim == 60 && s.ara_uretim == 30);
    assert(s.ortalama_bekleme_ms == 3.0 && s.bloke_ns == 6000000);
    assert(s.deadlock_sikligi == 0.2 && s.cpu_yuzde == 20.0);
    assert(metrics_ozet(t, 3, 0, 0, false, 0, &s) == EINVAL);
    assert(metrics_bekleme(&t[0], 10, 9, true) == EINVAL);
    assert(metrics_ozet(NULL, 0, 1000000000, 0, false, 0, &s) == 0);
    assert(s.ortalama_bekleme_ms == 0 && s.throughput == 0);
    t[0].ilk_uretim = UINT64_MAX;
    t[1].ilk_uretim = 1;
    assert(metrics_ozet(t, 3, 1000000000, 0, false, 0, &s) == EOVERFLOW);
    puts("PASS: metrik formülleri, ara aktarım, boş giriş, süre ve taşma kontrolü");
}

int main(void) {
    uint64_t t0 = zaman_ns(), cpu;
    assert(t0 != UINT64_MAX && bekle_ms(10) == 0);
    assert(zaman_ns() - t0 >= 10000000);
    assert(metrics_cpu_ns(&cpu) == 0);
    puts("PASS: monotonik saat, nanosleep ve süreç CPU saati");
    test_log();
    test_metrics();
    puts("KISI3_UNIT_TESTS_PASS");
    return 0;
}
