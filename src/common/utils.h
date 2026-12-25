#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>
#include <stdio.h>

/* Monotonik saat: duvar saatindeki değişikliklerden etkilenmez. */
uint64_t zaman_ns(void);
/* Kesinti durumunda kalan süre kadar beklemeye devam eder. */
int bekle_ms(uint64_t ms);
/* İş parçacıkları başlamadan önce çağrılır. Çıktı akışı çağırana aittir. */
int log_baslat(FILE *cikti);
/* Tek çağrı tek satırdır; kimlik ve biçimlendirilmiş mesaj satır sonu içermemelidir. */
int log_yaz(const char *thread_id, const char *bicim, ...);
/* Tüm iş parçacıkları toplandıktan sonra çağrılır. Akışı kapatmaz. */
int log_bitir(void);

/* Mevcut tampon ve thread modulleri icin uyumluluk. */
void zaman_baslat(void);
double zaman_ms(void);
void log_ayarla(int acik);

#endif
