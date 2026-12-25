#ifndef DEADLOCK_MONITOR_H
#define DEADLOCK_MONITOR_H

#include "deadlock.h"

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

/* İzleyici durumunu ve sayaçlarını sıfırlar (testler için, izleyici duruyorken). */
void deadlock_izleyici_sifirla(void);

/*
 * Verilen anlık durumu Hakan'ın deadlock_dongu_bul() algoritmasıyla tarar,
 * aktif döngü kümesini günceller ve yalnızca YENİ ortaya çıkan döngü sayısını döner.
 * Geçersiz durumda hata bayrağını işaretler ve -1 döner.
 */
int deadlock_izleyici_tara_durum(const DeadlockDurum *durum);

/* İzleyicide hata oluştuysa 0 dışı hata kodu, aksi halde 0 döner. */
int deadlock_izleyici_hata_kodu(void);

#endif /* DEADLOCK_MONITOR_H */
