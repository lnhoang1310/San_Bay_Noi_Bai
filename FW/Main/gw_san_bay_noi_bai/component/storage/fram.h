#ifndef __FRAM_H__
#define __FRAM_H__

/*
 * FRAM MB85RC256V: 32 KB, I2C toi 1 MHz, dia chi 16 bit, ghi khong can xoa / khong can cho,
 * ben 10^12 lan ghi.
 */

#include "esp_err.h"
#include "driver/i2c_master.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FRAM_SIZE_BYTES (32 * 1024)

    typedef struct
    {
        i2c_port_t i2c_port;
        int sda_gpio;
        int scl_gpio;
        uint8_t i2c_addr_7bit; /* 0 = 0x50 */
        uint32_t scl_hz;       /* 0 = 400 kHz */
    } fram_config_t;

    esp_err_t fram_init(const fram_config_t *cfg);
    bool fram_is_present(void);

    /* Doc / ghi lien tuc tu dia chi addr (0..32767). Thread-safe. */
    esp_err_t fram_read(uint16_t addr, void *buf, size_t len);
    esp_err_t fram_write(uint16_t addr, const void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif