#include "fram.h"
#include "i2c_bus.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>

static const char *TAG = "fram";

#define FRAM_CHUNK 128          /* so byte du lieu moi giao dich I2C */
#define FRAM_TIMEOUT_MS 100
#define FRAM_RETRY 3

static i2c_master_dev_handle_t s_dev = NULL;
static SemaphoreHandle_t s_lock = NULL;
static bool s_present = false;

esp_err_t fram_init(const fram_config_t *cfg)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    if (s_dev)
        return ESP_OK;

    esp_err_t err = i2c_bus_init(cfg->i2c_port, cfg->sda_gpio, cfg->scl_gpio, 7);
    if (err != ESP_OK)
        return err;

    uint8_t addr = cfg->i2c_addr_7bit ? cfg->i2c_addr_7bit : 0x50;
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = cfg->scl_hz ? cfg->scl_hz : 400000,
    };
    err = i2c_master_bus_add_device(i2c_bus_get_handle(cfg->i2c_port), &dev_cfg, &s_dev);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "add device loi: %s", esp_err_to_name(err));
        return err;
    }
    s_lock = xSemaphoreCreateMutex();

    /* Kiem tra co chip: probe dia chi */
    err = i2c_master_probe(i2c_bus_get_handle(cfg->i2c_port), addr, FRAM_TIMEOUT_MS);
    s_present = (err == ESP_OK);
    if (!s_present)
    {
        ESP_LOGE(TAG, "khong thay FRAM o dia chi 0x%02X (%s)", addr, esp_err_to_name(err));
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "FRAM MB85RC256V OK (0x%02X, %u KB)", addr, FRAM_SIZE_BYTES / 1024);
    return ESP_OK;
}

bool fram_is_present(void)
{
    return s_present;
}

static bool range_ok(uint16_t addr, size_t len)
{
    return (size_t)addr + len <= FRAM_SIZE_BYTES;
}

esp_err_t fram_read(uint16_t addr, void *buf, size_t len)
{
    if (!s_dev || !buf)
        return ESP_ERR_INVALID_STATE;
    if (!range_ok(addr, len))
        return ESP_ERR_INVALID_SIZE;
    if (len == 0)
        return ESP_OK;

    esp_err_t err = ESP_FAIL;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint8_t *p = (uint8_t *)buf;
    while (len)
    {
        size_t n = len > 512 ? 512 : len;
        uint8_t a[2] = {(uint8_t)(addr >> 8), (uint8_t)addr};
        for (int r = 0; r < FRAM_RETRY; r++)
        {
            err = i2c_master_transmit_receive(s_dev, a, 2, p, n, FRAM_TIMEOUT_MS);
            if (err == ESP_OK)
                break;
        }
        if (err != ESP_OK)
            break;
        addr += n;
        p += n;
        len -= n;
    }
    xSemaphoreGive(s_lock);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "doc loi: %s", esp_err_to_name(err));
    return err;
}

esp_err_t fram_write(uint16_t addr, const void *buf, size_t len)
{
    if (!s_dev || !buf)
        return ESP_ERR_INVALID_STATE;
    if (!range_ok(addr, len))
        return ESP_ERR_INVALID_SIZE;
    if (len == 0)
        return ESP_OK;

    esp_err_t err = ESP_FAIL;
    uint8_t tx[2 + FRAM_CHUNK];
    const uint8_t *p = (const uint8_t *)buf;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    while (len)
    {
        size_t n = len > FRAM_CHUNK ? FRAM_CHUNK : len;
        tx[0] = (uint8_t)(addr >> 8);
        tx[1] = (uint8_t)addr;
        memcpy(tx + 2, p, n);
        for (int r = 0; r < FRAM_RETRY; r++)
        {
            err = i2c_master_transmit(s_dev, tx, n + 2, FRAM_TIMEOUT_MS);
            if (err == ESP_OK)
                break;
        }
        if (err != ESP_OK)
            break;
        addr += n;
        p += n;
        len -= n;
    }
    xSemaphoreGive(s_lock);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "ghi loi: %s", esp_err_to_name(err));
    return err;
}