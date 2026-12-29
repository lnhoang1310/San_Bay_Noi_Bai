#include "rtc_pcf8563.h"
#include "i2c_bus.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "rtc_pcf8563";

#define PCF8563_ADDR     0x51
#define PCF8563_CLK_HZ   100000
#define REG_CTRL1        0x00
#define REG_SECONDS      0x02 /* 0x02..0x08: giay, phut, gio, ngay, thu, thang (bit7 = the ky), nam */
#define REG_CLKOUT       0x0D
#define I2C_TIMEOUT_MS   100

static i2c_master_dev_handle_t s_dev = NULL;
static bool s_present = false;

static uint8_t bcd2dec(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t dec2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

esp_err_t rtc_pcf8563_init(const rtc_pcf8563_config_t *cfg)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    if (s_dev)
        return ESP_OK; /* da khoi tao roi (vd peripheral_test goi truoc) */

    esp_err_t err = i2c_bus_init(cfg->i2c_port, cfg->sda_gpio, cfg->scl_gpio, 7);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "i2c_bus_init loi: %s", esp_err_to_name(err));
        return err;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = cfg->i2c_addr_7bit ? cfg->i2c_addr_7bit : PCF8563_ADDR,
        .scl_speed_hz = PCF8563_CLK_HZ,
    };
    err = i2c_master_bus_add_device(i2c_bus_get_handle(cfg->i2c_port), &dev_cfg, &s_dev);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "i2c_master_bus_add_device loi: %s", esp_err_to_name(err));
        return err;
    }

    /* Control 1 = 0: dong ho chay (bit STOP = 0), che do thuong. Tat CLKOUT (khong dung) cho bot nhieu */
    uint8_t ctrl[3] = {REG_CTRL1, 0x00, 0x00};
    err = i2c_master_transmit(s_dev, ctrl, sizeof(ctrl), I2C_TIMEOUT_MS);
    if (err == ESP_OK)
    {
        uint8_t clk[2] = {REG_CLKOUT, 0x00};
        i2c_master_transmit(s_dev, clk, sizeof(clk), I2C_TIMEOUT_MS);
    }
    s_present = (err == ESP_OK);

    if (s_present)
        ESP_LOGI(TAG, "PCF8563 OK (port=%d sda=%d scl=%d)%s", cfg->i2c_port, cfg->sda_gpio, cfg->scl_gpio,
                 rtc_pcf8563_lost_power() ? " -- da mat nguon (bit VL), gio chua dang tin" : "");
    else
        ESP_LOGW(TAG, "PCF8563 khong phan hoi (co gan chip khong / dung dia chi 0x%02X khong?)", dev_cfg.device_address);
    return ESP_OK;
}

bool rtc_pcf8563_is_present(void) { return s_present; }

esp_err_t rtc_pcf8563_get_time(struct tm *out)
{
    if (!s_present || !out)
        return ESP_ERR_INVALID_STATE;

    uint8_t reg = REG_SECONDS;
    uint8_t d[7];
    esp_err_t err = i2c_master_transmit_receive(s_dev, &reg, 1, d, sizeof(d), I2C_TIMEOUT_MS);
    if (err != ESP_OK)
        return err;

    memset(out, 0, sizeof(*out));
    out->tm_sec = bcd2dec(d[0] & 0x7F);
    out->tm_min = bcd2dec(d[1] & 0x7F);
    out->tm_hour = bcd2dec(d[2] & 0x3F);
    out->tm_mday = bcd2dec(d[3] & 0x3F);
    out->tm_wday = d[4] & 0x07;
    out->tm_mon = bcd2dec(d[5] & 0x1F) - 1;
    out->tm_year = bcd2dec(d[6]) + ((d[5] & 0x80) ? 200 : 100); /* bit the ky: 0 = 20xx */
    out->tm_isdst = -1;
    return ESP_OK;
}

esp_err_t rtc_pcf8563_set_time(const struct tm *t)
{
    if (!s_present || !t)
        return ESP_ERR_INVALID_STATE;

    int year = t->tm_year + 1900;
    if (year < 2000 || year > 2199)
        return ESP_ERR_INVALID_ARG;

    uint8_t d[8];
    d[0] = REG_SECONDS;
    d[1] = dec2bcd((uint8_t)t->tm_sec) & 0x7F; /* VL = 0 */
    d[2] = dec2bcd((uint8_t)t->tm_min);
    d[3] = dec2bcd((uint8_t)t->tm_hour);
    d[4] = dec2bcd((uint8_t)t->tm_mday);
    d[5] = (uint8_t)(t->tm_wday & 0x07);
    d[6] = dec2bcd((uint8_t)(t->tm_mon + 1)) | (year >= 2100 ? 0x80 : 0x00);
    d[7] = dec2bcd((uint8_t)(year % 100));
    return i2c_master_transmit(s_dev, d, sizeof(d), I2C_TIMEOUT_MS);
}

bool rtc_pcf8563_lost_power(void)
{
    if (!s_present)
        return true;
    uint8_t reg = REG_SECONDS, sec;
    if (i2c_master_transmit_receive(s_dev, &reg, 1, &sec, 1, I2C_TIMEOUT_MS) != ESP_OK)
        return true;
    return (sec & 0x80) != 0; /* VL */
}