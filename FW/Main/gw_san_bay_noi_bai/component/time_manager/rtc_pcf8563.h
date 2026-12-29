#ifndef __RTC_PCF8563_H__
#define __RTC_PCF8563_H__

/*
 * RTC PCF8563T (I2C 0x51, pin CR1220 du phong). Thay DS3231 cua phan cung cu.
 *   - Gio luu trong chip la gio dia phuong (ntp_time ghi bang localtime).
 *   - Bit VL (thanh ghi giay) = 1: chip da mat nguon / pin yeu -> gio KHONG dang tin (rtc_pcf8563_lost_power).
 */

#include "esp_err.h"
#include "driver/i2c_master.h"
#include <time.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        i2c_port_t i2c_port;
        int sda_gpio;
        int scl_gpio;
        uint8_t i2c_addr_7bit; /* 0 = 0x51 */
    } rtc_pcf8563_config_t;

    esp_err_t rtc_pcf8563_init(const rtc_pcf8563_config_t *cfg);
    bool rtc_pcf8563_is_present(void);
    esp_err_t rtc_pcf8563_get_time(struct tm *out);
    /* Ghi gio + xoa bit VL */
    esp_err_t rtc_pcf8563_set_time(const struct tm *t);
    /* true = chip da mat nguon (bit VL) hoac khong doc duoc */
    bool rtc_pcf8563_lost_power(void);

#ifdef __cplusplus
}
#endif

#endif