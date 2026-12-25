#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include <errno.h>

/* Metnin başındaki ve sonundaki boşlukları temizler. */
static char *temizle(char *metin)
{
    while (isspace((unsigned char)*metin))
        metin++;

    char *son = metin + strlen(metin);

    while (son > metin && isspace((unsigned char)son[-1]))
        son--;

    *son = '\0';

    return metin;
}

/* Metni pozitif bir tam sayıya dönüştürür. */
static int sayi_oku(const char *metin, int *sonuc)
{
    char *son;

    errno = 0;
    long deger = strtol(metin, &son, 10);

    if (errno != 0 || son == metin || *son != '\0' ||
        deger <= 0 || deger > INT_MAX)
        return -1;

    *sonuc = (int)deger;

    return 0;
}

/* Tampon ve thread isimlerinin uzunluğunu ve biçimini kontrol eder. */
static int ad_gecerli(const char *ad)
{
    size_t uzunluk = strlen(ad);

    if (uzunluk == 0 || uzunluk >= AD_UZUNLUK)
        return 0;

    if (!isalpha((unsigned char)ad[0]))
        return 0;

    for (size_t i = 1; i < uzunluk; i++)
    {
        if (!isalnum((unsigned char)ad[i]) && ad[i] != '_')
            return 0;
    }

    return 1;
}

/* P1, P2 veya C1, C2 gibi thread isimlerini kontrol eder. */
static int thread_adi_gecerli(const char *ad, char tur)
{
    if (!ad_gecerli(ad) || ad[0] != tur || ad[1] == '\0')
        return 0;

    for (size_t i = 1; ad[i] != '\0'; i++)
    {
        if (!isdigit((unsigned char)ad[i]))
            return 0;
    }

    return 1;
}

/* Tamponun Ayarlar yapısındaki indeksini bulur. */
static int tampon_bul(const Ayarlar *a, const char *ad)
{
    for (int i = 0; i < a->tampon_sayisi; i++)
    {
        if (strcmp(a->tamponlar[i].ad, ad) == 0)
            return i;
    }

    return -1;
}

/* Thread'in Ayarlar yapısındaki indeksini bulur. */
static int thread_bul(const Ayarlar *a, const char *ad)
{
    for (int i = 0; i < a->thread_sayisi; i++)
    {
        if (strcmp(a->threadler[i].ad, ad) == 0)
            return i;
    }

    return -1;
}

/* A[22] gibi tampon tanımlarını ayrıştırır. */
static const char *tampon_oku(char *satir, Ayarlar *a)
{
    char *acilis = strchr(satir, '[');
    char *kapanis = strchr(acilis + 1, ']');

    if (kapanis == NULL || *temizle(kapanis + 1) != '\0')
        return "Gecersiz tampon tanimi.";

    *acilis = '\0';
    *kapanis = '\0';

    char *ad = temizle(satir);
    char *kapasite_metni = temizle(acilis + 1);

    int kapasite;

    if (!ad_gecerli(ad))
        return "Gecersiz tampon adi.";

    if (sayi_oku(kapasite_metni, &kapasite) != 0)
        return "Tampon kapasitesi pozitif bir tam sayi olmali.";

    if (tampon_bul(a, ad) != -1)
        return "Tampon daha once tanimlanmis.";

    if (a->tampon_sayisi >= MAKS_TAMPON)
        return "Maksimum tampon sayisi asildi.";

    TamponAyari *tampon = &a->tamponlar[a->tampon_sayisi];

    strcpy(tampon->ad, ad);
    tampon->kapasite = kapasite;

    a->tampon_sayisi++;

    return NULL;
}

/* P1>A, A>C1 ve B>C3>A biçimindeki bağlantıları ayrıştırır. */
static const char *baglanti_oku(char *satir, Ayarlar *a)
{
    char *ok1 = strchr(satir, '>');
    *ok1 = '\0';

    char *ilk = temizle(satir);
    char *ikinci = ok1 + 1;
    char *ucuncu = NULL;

    char *ok2 = strchr(ikinci, '>');

    if (ok2 != NULL)
    {
        *ok2 = '\0';
        ucuncu = temizle(ok2 + 1);
    }

    ikinci = temizle(ikinci);

    ThreadAyari yeni = {0};

    yeni.giris_tampon = TAMPON_YOK;
    yeni.cikis_tampon = TAMPON_YOK;

    const char *thread_adi;

    /* Üretici: P1>A */
    if (thread_adi_gecerli(ilk, 'P') && ucuncu == NULL)
    {
        thread_adi = ilk;
        yeni.tur = URETICI;
        yeni.cikis_tampon = tampon_bul(a, ikinci);

        if (yeni.cikis_tampon == TAMPON_YOK)
            return "Ureticinin cikis tamponu tanimlanmamis.";
    }
    /* Tüketici: A>C1 veya B>C3>A */
    else if (thread_adi_gecerli(ikinci, 'C'))
    {
        thread_adi = ikinci;
        yeni.tur = TUKETICI;
        yeni.giris_tampon = tampon_bul(a, ilk);

        if (yeni.giris_tampon == TAMPON_YOK)
            return "Tuketicinin giris tamponu tanimlanmamis.";

        if (ucuncu != NULL)
        {
            yeni.cikis_tampon = tampon_bul(a, ucuncu);

            if (yeni.cikis_tampon == TAMPON_YOK)
                return "Tuketicinin cikis tamponu tanimlanmamis.";

            if (yeni.cikis_tampon == yeni.giris_tampon)
                return "Tuketicinin giris ve cikis tamponu ayni olamaz.";
        }
    }
    else
    {
        return "Gecersiz thread baglantisi.";
    }

    if (thread_bul(a, thread_adi) != -1)
        return "Thread daha once tanimlanmis.";

    if (a->thread_sayisi >= MAKS_THREAD)
        return "Maksimum thread sayisi asildi.";

    strcpy(yeni.ad, thread_adi);

    a->threadler[a->thread_sayisi] = yeni;
    a->thread_sayisi++;

    return NULL;
}

/* t:60, P1:10 ve deadlock:1 gibi ayarları ayrıştırır. */
static const char *deger_oku(char *satir, Ayarlar *a,
                            int *deadlock_tanimlandi)
{
    char *ayirac = strchr(satir, ':');
    *ayirac = '\0';

    char *ad = temizle(satir);
    char *metin = temizle(ayirac + 1);

    int deger;

    /* Programın toplam çalışma süresi. */
    if (strcmp(ad, "t") == 0)
    {
        if (a->sure_sn != 0)
            return "Calisma suresi tekrar tanimlanmis.";

        if (sayi_oku(metin, &deger) != 0)
            return "Gecersiz calisma suresi.";

        a->sure_sn = deger;
    }
    /* Deney 3 için kilitlenme modu. */
    else if (strcmp(ad, "deadlock") == 0)
    {
        if (*deadlock_tanimlandi)
            return "Deadlock modu tekrar tanimlanmis.";

        if (strcmp(metin, "0") != 0 &&
            strcmp(metin, "1") != 0)
            return "Deadlock modu 0 veya 1 olmali.";

        a->kilitlenme_modu = metin[0] - '0';
        *deadlock_tanimlandi = 1;
    }
    /* Thread'in milisaniye cinsinden çalışma aralığı. */
    else
    {
        int indeks = thread_bul(a, ad);

        if (indeks == -1)
            return "Zamanlamasi verilen thread tanimlanmamis.";

        if (a->threadler[indeks].sure_ms != 0)
            return "Thread zamanlamasi tekrar tanimlanmis.";

        if (sayi_oku(metin, &deger) != 0)
            return "Gecersiz thread zamanlamasi.";

        a->threadler[indeks].sure_ms = deger;
    }

    return NULL;
}

/* Yapılandırma dosyasını okur ve Ayarlar yapısını doldurur. */
int config_oku(const char *dosya_adi, Ayarlar *a)
{
    if (dosya_adi == NULL || a == NULL)
        return -1;

    FILE *dosya = fopen(dosya_adi, "r");

    if (dosya == NULL)
    {
        fprintf(stderr, "Config dosyasi acilamadi: %s\n", dosya_adi);
        return -1;
    }

    Ayarlar ayar = {0};

    char satir[256];
    int satir_no = 0;
    int deadlock_tanimlandi = 0;

    const char *hata = NULL;

    while (fgets(satir, sizeof(satir), dosya) != NULL)
    {
        satir_no++;

        if (strchr(satir, '\n') == NULL && !feof(dosya))
        {
            hata = "Satir cok uzun.";
            break;
        }

        /* Yorumları kaldır. */
        char *yorum = strstr(satir, "//");

        if (yorum != NULL)
            *yorum = '\0';

        char *metin = temizle(satir);

        /* Boş satırları ve yorum satırlarını atla. */
        if (*metin == '\0')
            continue;

        if (strchr(metin, '[') != NULL)
            hata = tampon_oku(metin, &ayar);
        else if (strchr(metin, '>') != NULL)
            hata = baglanti_oku(metin, &ayar);
        else if (strchr(metin, ':') != NULL)
            hata = deger_oku(metin, &ayar, &deadlock_tanimlandi);
        else
            hata = "Taninmayan config satiri.";

        if (hata != NULL)
            break;
    }

    if (ferror(dosya) && hata == NULL)
        hata = "Dosya okunurken hata olustu.";

    fclose(dosya);

    if (hata != NULL)
    {
        fprintf(stderr, "Satir %d: %s\n", satir_no, hata);
        return -1;
    }

    /* Zorunlu yapılandırma bilgilerinin kontrolü. */
    if (ayar.tampon_sayisi == 0)
    {
        fprintf(stderr, "En az bir tampon tanimlanmali.\n");
        return -1;
    }

    if (ayar.sure_sn <= 0)
    {
        fprintf(stderr, "Programin calisma suresi tanimlanmamis.\n");
        return -1;
    }

    if (ayar.thread_sayisi < 3)
    {
        fprintf(stderr, "En az 3 thread tanimlanmali.\n");
        return -1;
    }

    /* Her thread için çalışma aralığı verilmiş olmalı. */
    for (int i = 0; i < ayar.thread_sayisi; i++)
    {
        if (ayar.threadler[i].sure_ms <= 0)
        {
            fprintf(stderr, "%s icin zamanlama tanimlanmamis.\n",
                    ayar.threadler[i].ad);

            return -1;
        }
    }

    /* Yalnızca başarılı okumada sonuç yapısını güncelle. */
    *a = ayar;

    return 0;
}

/* Okunan yapılandırmayı kontrol amacıyla ekrana yazdırır. */
void config_yazdir(const Ayarlar *a)
{
    if (a == NULL)
        return;

    printf("\n--- CONFIG BILGILERI ---\n");

    printf("Calisma suresi: %d saniye\n", a->sure_sn);
    printf("Deadlock modu: %s\n",
           a->kilitlenme_modu ? "Aktif" : "Pasif");

    printf("\nTamponlar (%d):\n", a->tampon_sayisi);

    for (int i = 0; i < a->tampon_sayisi; i++)
    {
        printf("%s: kapasite=%d\n",
               a->tamponlar[i].ad,
               a->tamponlar[i].kapasite);
    }

    printf("\nThreadler (%d):\n", a->thread_sayisi);

    for (int i = 0; i < a->thread_sayisi; i++)
    {
        const ThreadAyari *t = &a->threadler[i];

        const char *giris = t->giris_tampon == TAMPON_YOK
            ? "-"
            : a->tamponlar[t->giris_tampon].ad;

        const char *cikis = t->cikis_tampon == TAMPON_YOK
            ? "-"
            : a->tamponlar[t->cikis_tampon].ad;

        printf("%s | %s | Giris: %s | Cikis: %s | Sure: %d ms\n",
               t->ad,
               t->tur == URETICI ? "Uretici" : "Tuketici",
               giris,
               cikis,
               t->sure_ms);
    }
}