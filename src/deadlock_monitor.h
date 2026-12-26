#ifndef DEADLOCK_MONITOR_H
#define DEADLOCK_MONITOR_H

#include "deadlock.h"
#include <stdint.h>

/* A. Anlık olarak bloke olmuş bir thread'in bilgisi. */
typedef struct {
    int thread_indeks;
    char thread_adi[AD_UZUNLUK];
    int kaynak_indeks;
    char kaynak_adi[AD_UZUNLUK];
    BeklemeTuru bekleme_turu;    /* KILIT_BEKLIYOR veya KOSUL_BEKLIYOR */
    uint64_t bekleme_suresi_ms;  /* Ölçülebiliyorsa geçen bekleme süresi (ms) */
} BlokeThreadBilgi;

/* B. Çekişme altındaki bir kaynağın (mutex/tampon) anlık bilgisi. */
typedef struct {
    int kaynak_indeks;
    char kaynak_adi[AD_UZUNLUK];
    int sahip_indeks;                       /* -1 ise şu an kilit sahibi yok */
    char sahip_adi[AD_UZUNLUK];             /* Sahip thread adı veya "-" */
    int bekleyen_sayisi;
    int bekleyen_indeksler[MAKS_THREAD];
    BeklemeTuru bekleyen_turler[MAKS_THREAD];
    int kilit_bekleyen_sayisi;              /* KILIT_BEKLIYOR durumundaki thread sayısı */
    int kosul_bekleyen_sayisi;              /* KOSUL_BEKLIYOR durumundaki thread sayısı */
} KaynakCekismeBilgi;

/* C. Tutarlı anlık görüntü üzerinden birleşik analiz sonucu. */
typedef struct {
    int bloke_sayisi;
    BlokeThreadBilgi blokeler[MAKS_THREAD];

    int cekisme_sayisi;
    KaynakCekismeBilgi cekismeler[MAKS_TAMPON];

    int dongu_sayisi;
    int dongu_id[MAKS_THREAD];
} DeadlockAnaliz;

/* İzleyici thread'ini başlatır (main.c içindeki zayıf tanımı geçersiz kılar). */
void kilitlenme_izleyici_baslat(void);

/* İzleyici thread'ini durdurur ve toplar. */
void kilitlenme_izleyici_durdur(void);

/*
 * Benzersiz (mükerrer olmayan) wait-for graph döngü sayısını döndürür.
 * İzleyici başlatılamadıysa veya tarama hatası oluştuysa -1 döner;
 * hatalar sessizce 0 olarak raporlanmaz.
 */
long tespit_edilen_kilitlenme_sayisi(void);

/* İzleyici boyunca gözlenen benzersiz bloke thread olay sayısını döner (-1: hata). */
long tespit_edilen_bloke_olay_sayisi(void);

/* İzleyici boyunca gözlenen benzersiz kaynak çekişmesi olay sayısını döner (-1: hata). */
long tespit_edilen_cekisme_olay_sayisi(void);

/* İzleyici durumunu ve sayaçlarını sıfırlar (testler için, izleyici duruyorken). */
void deadlock_izleyici_sifirla(void);

/*
 * Tutarlı bir DeadlockDurum anlık görüntüsü üzerinde üç durumu ayrı ayrı analiz eder:
 *   A) Bloke olmuş thread'ler (KILIT_BEKLIYOR ve KOSUL_BEKLIYOR ayrı ayrı)
 *   B) Kaynak çekişmesi (sahip + bekleyen thread'ler)
 *   C) Gerçek döngüsel kilitlenme (Hakan'ın deadlock_dongu_bul() algoritmasıyla)
 * Geçersiz girişte -1, başarıda 0 döner.
 */
int deadlock_analiz_et(const DeadlockDurum *durum, uint64_t simdi_ms,
                       DeadlockAnaliz *analiz);

/*
 * Verilen anlık durumu analiz eder, aktif döngü/çekişme/bloke kümelerini günceller
 * ve yalnızca YENİ ortaya çıkan gerçek deadlock döngü sayısını döner.
 * Geçersiz durumda hata bayrağını işaretler ve -1 döner.
 */
int deadlock_izleyici_tara_durum(const DeadlockDurum *durum);

/* İzleyicide hata oluştuysa 0 dışı hata kodu, aksi halde 0 döner. */
int deadlock_izleyici_hata_kodu(void);

#endif /* DEADLOCK_MONITOR_H */
