#ifndef __SD_CARD_H__
#define __SD_CARD_H__

/*
 * The microSD qua SPI, FAT. Co chan card-detect -> rut / cam lai the luc dang chay:
 *   - Task noi bo kiem tra moi giay: co the ma chua mount -> mount; mat the -> unmount.
 *   - Ghi / doc file loi -> goi sd_card_report_error(): unmount roi tu mount lai lan kiem tra sau.
 * Moi thao tac file tren the phai nam giua sd_card_lock() / sd_card_unlock() (task sd_card co the unmount
 * bat ky luc nao khi rut the) va phai kiem tra sd_card_is_mounted() sau khi lock.
 * KHONG tu format the: the loi dinh dang -> bao loi, can format FAT32 tren may tinh.
 */

#include "esp_err.h"
#include "driver/spi_common.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        spi_host_device_t host;
        int cs_gpio;
        int sck_gpio;
        int mosi_gpio;
        int miso_gpio;
        int cd_gpio;         /* -1 = khong co chan card-detect (coi nhu luon co the) */
        int cd_active_level; /* muc logic khi CO the */
        const char *mount_point; /* vd "/sdcard" */
        uint32_t max_freq_khz;   /* 0 = 20000 */
    } sd_card_config_t;

    /* Su kien the (goi tu task sd_card, NGOAI lock -> trong callback duoc goi sd_card_lock / doc ghi file).
     * Callback nen ngan, khong chan lau. */
    typedef enum
    {
        SD_CARD_EVENT_MOUNTED = 0, /* vua mount xong (luc boot, cam the, hoac tu mount lai sau loi) */
        SD_CARD_EVENT_REMOVED,     /* rut the */
        SD_CARD_EVENT_MOUNT_FAILED, /* co the nhung mount loi (bao 1 lan moi lan cam, khong lap lai moi 10 s) */
        SD_CARD_EVENT_IO_ERROR,    /* loi doc/ghi -> da unmount, se tu mount lai */
    } sd_card_event_t;

    typedef void (*sd_card_event_cb_t)(sd_card_event_t ev, void *ctx);

    esp_err_t sd_card_init(const sd_card_config_t *cfg);

    /* Dang ky nhan su kien (1 callback). Goi truoc hoac sau sd_card_init deu duoc;
     * neu the da mount san thi KHONG phat lai MOUNTED -> kiem tra sd_card_is_mounted() sau khi dang ky. */
    void sd_card_set_event_cb(sd_card_event_cb_t cb, void *ctx);

    bool sd_card_lock(uint32_t timeout_ms);
    void sd_card_unlock(void);

    bool sd_card_is_present(void);
    bool sd_card_is_mounted(void);
    const char *sd_card_mount_point(void);

    /* Bao loi doc/ghi -> unmount, tu mount lai sau. Goi khi DANG giu lock. */
    void sd_card_report_error(void);

    /* Dung luong (byte). false neu chua mount */
    bool sd_card_get_space(uint64_t *total_bytes, uint64_t *free_bytes);

    /* Tao thu muc (bo qua neu da co). Goi khi dang giu lock. */
    bool sd_card_mkdir(const char *path);

#ifdef __cplusplus
}
#endif

#endif