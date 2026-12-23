/*
 * utils.h
 * --------------------------------------------------------------
 * Ortak yardımcı fonksiyonlar: zaman ölçümü ve thread-safe loglama.
 *
 * NOT: Bu dosya Kişi 3'ün sorumluluğundadır. Buradaki sürüm, tampon
 * modülünü test edebilmek için yazılmış basit bir başlangıç sürümüdür.
 * Kişi 3 kendi sürümünü yazdıysa fonksiyon adlarını ona göre eşleyin.
 * --------------------------------------------------------------
 */
#ifndef UTILS_H
#define UTILS_H

/* Program başlangıcından bu yana geçen süreyi milisaniye olarak döner. */
double zaman_ms(void);

/* Zaman sayacını sıfırlar; main() başında bir kez çağrılmalıdır. */
void zaman_baslat(void);

/* Verilen milisaniye kadar bekler (sleep() saniye aldığı için nanosleep kullanır). */
void bekle_ms(int ms);

/*
 * printf biçiminde log satırı yazar. Satırın başına zaman damgası eklenir.
 * Kendi mutex'iyle korunduğu için farklı thread'lerin satırları karışmaz.
 */
void log_yaz(const char *bicim, ...);

/* 0 verilirse loglar susturulur (uzun deneylerde ekranı boğmamak için). */
void log_ayarla(int acik);

#endif /* UTILS_H */
