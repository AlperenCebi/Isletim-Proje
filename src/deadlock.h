#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "config.h"
#include <stdint.h>

/* Thread'in bekleme durumları. */
typedef enum {
    BEKLEMIYOR,
    KILIT_BEKLIYOR,
    KOSUL_BEKLIYOR
} BeklemeTuru;

/* Bir thread'in anlık bekleme bilgileri. */
typedef struct {
    char ad[AD_UZUNLUK];
    BeklemeTuru bekleme_turu;
    int beklenen_kaynak;
    uint64_t bekleme_baslangic_ms;
} ThreadDurumu;

/* Bir mutex kaynağının sahiplik bilgileri. */
typedef struct {
    char ad[AD_UZUNLUK];
    int sahip;
} KaynakDurumu;

/* Sistemin kaynak ve thread takip tablosu. */
typedef struct {
    int thread_sayisi;
    int kaynak_sayisi;

    ThreadDurumu threadler[MAKS_THREAD];
    KaynakDurumu kaynaklar[MAKS_TAMPON];
} DeadlockDurum;

/* Takip tablosunu config bilgilerine göre hazırlar. */
int deadlock_hazirla(const Ayarlar *ayar);

/* Tampon modülünden gelen kilit bildirimleri. */
void kaynak_bekliyor(const char *thread_adi,
                     const char *kaynak_adi);

void kaynak_aldi(const char *thread_adi,
                 const char *kaynak_adi);

void kaynak_birakti(const char *thread_adi,
                    const char *kaynak_adi);

void kaynak_vazgecti(const char *thread_adi,
                     const char *kaynak_adi);

/* Tampon dolu veya boş olduğu için beklemeyi kaydeder. */
void kaynak_kosul_bekliyor(const char *thread_adi,
                           const char *kaynak_adi);

/* Takip tablosunun güvenli bir kopyasını verir. */
void deadlock_anlik_durum(DeadlockDurum *durum);

/* Kaynak takip tablosundan bekleme grafiğini oluşturur. */
void deadlock_grafik_olustur(const DeadlockDurum *durum,
                            int grafik[MAKS_THREAD]);

/*
 * DFS ile döngüleri tespit eder.
 * Bulunan döngü sayısını döndürür.
 * Döngüde olmayan thread'lerin dongu_id değeri -1 olur.
 * Aynı döngüdeki thread'ler aynı kimliği alır.
 */
int deadlock_dongu_bul(const DeadlockDurum *durum,
                       int dongu_id[MAKS_THREAD]);

#endif