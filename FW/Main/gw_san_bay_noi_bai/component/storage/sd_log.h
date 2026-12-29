#ifndef __SD_LOG_H__
#define __SD_LOG_H__

/*
 * Ghi toan bo log he thong (ESP_LOGx) vao the nho, van in ra UART nhu cu.
 *   - File theo ngay: <mount>/LOG/YYYYMMDD.LOG (chua co gio dung -> 00000000.LOG)
 *   - Moi dong co gio thuc "YYYY-MM-DD HH:MM:SS" (chua co gio -> "+<giay tu luc khoi dong>")
 *   - Log dua qua ring buffer -> task rieng ghi the moi 2 giay (khong chan task goi ESP_LOG).
 *     Ring day / khong co the -> bo log (dem so dong bi bo, ghi 1 dong bao vao file khi ghi lai duoc).
 *   - Tu xoa file log cu hon keep_days ngay; the gan day (< 5% trong) -> xoa file cu nhat.
 * Can sd_card_init() truoc.
 */

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SD_LOG_DIR "LOG"

    esp_err_t sd_log_init(int keep_days);

    /* Ghi ngay phan dang cho xuong the (vd truoc khi esp_restart) */
    void sd_log_flush(void);

    /* So dong log bi bo tu luc khoi dong (ring day / khong co the) */
    uint32_t sd_log_dropped(void);

    /* Duyet danh sach file log (ten 8.3, kich thuoc). Tu lock the. Tra so file. */
    int sd_log_list(void (*cb)(const char *name, uint32_t size, void *ctx), void *ctx);

    /* Ten file hop le (YYYYMMDD.LOG) -> ghi duong dan day du vao out */
    bool sd_log_path(const char *name, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif

#endif
