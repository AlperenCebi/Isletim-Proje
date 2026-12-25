#define _POSIX_C_SOURCE 200809L

#include "../src/config.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int gecici_config_test(const char *icerik, int beklenen_basari)
{
    char sablon[] = "/tmp/isletim_cfg_test_XXXXXX";
    int fd = mkstemp(sablon);
    assert(fd >= 0);

    FILE *f = fdopen(fd, "w");
    assert(f != NULL);
    fputs(icerik, f);
    fclose(f);

    Ayarlar a;
    memset(&a, 0, sizeof(a));
    int rc = config_oku(sablon, &a);
    unlink(sablon);

    if (beklenen_basari) {
        return rc == 0;
    }
    return rc != 0;
}

static void test_mevcut_configler(void)
{
    const char *dosyalar[] = {
        "configs/D1.cfg",
        "configs/D2.cfg",
        "configs/D3.cfg",
        "configs/D4.cfg",
        "configs/D5.cfg",
        "configs/ornek.txt",
        "configs/kilitlenme_test.txt"
    };

    for (size_t i = 0; i < sizeof(dosyalar) / sizeof(dosyalar[0]); i++) {
        Ayarlar a;
        memset(&a, 0, sizeof(a));
        assert(config_oku(dosyalar[i], &a) == 0);
        assert(a.tampon_sayisi >= 1);
        assert(a.thread_sayisi >= 3);
        assert(a.sure_sn > 0);
    }

    /* D3: deadlock:1 ve karsilikli aktarım (A>C3>B ve B>C4>A) korunmalı. */
    Ayarlar d3;
    memset(&d3, 0, sizeof(d3));
    assert(config_oku("configs/D3.cfg", &d3) == 0);
    assert(d3.kilitlenme_modu == 1);
    assert(d3.tampon_sayisi == 2);

    int c3_ok = 0, c4_ok = 0;
    for (int i = 0; i < d3.thread_sayisi; i++) {
        const ThreadAyari *t = &d3.threadler[i];
        if (strcmp(t->ad, "C3") == 0) {
            assert(t->tur == TUKETICI);
            assert(strcmp(d3.tamponlar[t->giris_tampon].ad, "A") == 0);
            assert(strcmp(d3.tamponlar[t->cikis_tampon].ad, "B") == 0);
            c3_ok = 1;
        } else if (strcmp(t->ad, "C4") == 0) {
            assert(t->tur == TUKETICI);
            assert(strcmp(d3.tamponlar[t->giris_tampon].ad, "B") == 0);
            assert(strcmp(d3.tamponlar[t->cikis_tampon].ad, "A") == 0);
            c4_ok = 1;
        }
    }
    assert(c3_ok && c4_ok);
    puts("PASS: D1-D5 ve ornek/kilitlenme config dogrulamasi (D3 karsilikli aktarım dahil)");
}

static void test_negatif_configler(void)
{
    Ayarlar a;
    assert(config_oku(NULL, &a) != 0);
    assert(config_oku("/tmp/kesinlikle_olmayan_dosya_xyz.cfg", &a) != 0);

    /* Tampon yok */
    assert(gecici_config_test("t:10\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Sure yok */
    assert(gecici_config_test("A[5]\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Gecersiz sureler */
    assert(gecici_config_test("A[5]\nt:0\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));
    assert(gecici_config_test("A[5]\nt:-5\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));
    assert(gecici_config_test("A[5]\nt:999999999999\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* 3'ten az thread */
    assert(gecici_config_test("A[5]\nt:10\nP1>A\nA>C1\nP1:10\nC1:10\n", 0));

    /* Eksik zamanlama */
    assert(gecici_config_test("A[5]\nt:10\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\n", 0));

    /* Bilinmeyen tampon */
    assert(gecici_config_test("A[5]\nt:10\nP1>Z\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Tekrar tanimlanan tampon */
    assert(gecici_config_test("A[5]\nA[6]\nt:10\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Tekrar tanimlanan thread */
    assert(gecici_config_test("A[5]\nt:10\nP1>A\nP1>A\nA>C1\nP1:10\nC1:10\n", 0));

    /* Gecersiz deadlock degeri */
    assert(gecici_config_test("A[5]\nt:10\ndeadlock:2\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Sifir ve negatif kapasite */
    assert(gecici_config_test("A[0]\nt:10\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));
    assert(gecici_config_test("A[-4]\nt:10\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Ayni tampona oz-aktarim (A>C1>A) */
    assert(gecici_config_test("A[5]\nt:10\ndeadlock:1\nP1>A\nA>C1>A\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Taninmayan satir */
    assert(gecici_config_test("A[5]\nt:10\nGECErsizSatir\nP1>A\nA>C1\nA>C2\nP1:10\nC1:10\nC2:10\n", 0));

    /* Cok uzun satir (>255 karakter) */
    char uzun[400];
    memset(uzun, 'A', 300);
    uzun[300] = '\n';
    uzun[301] = '\0';
    assert(gecici_config_test(uzun, 0));

    puts("PASS: config negatif testleri (16 senaryo)");
}

int main(void)
{
    test_mevcut_configler();
    test_negatif_configler();
    puts("CONFIG_TESTS_PASS");
    return 0;
}
