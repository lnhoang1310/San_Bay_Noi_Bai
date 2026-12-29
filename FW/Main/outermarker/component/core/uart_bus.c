#include "uart_bus.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "uart_bus";

static SemaphoreHandle_t s_lock[UART_NUM_MAX];

esp_err_t uart_bus_init(const uart_bus_config_t *cfg)
{
    if (!cfg || cfg->port >= UART_NUM_MAX)
        return ESP_ERR_INVALID_ARG;
    if (s_lock[cfg->port])
        return ESP_OK; /* da init */

    uart_config_t uc = {
        .baud_rate = cfg->baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = cfg->parity,
        .stop_bits = cfg->stop ? cfg->stop : UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    int rxb = cfg->rx_buffer_size ? (int)cfg->rx_buffer_size : 1024;

    esp_err_t err = uart_driver_install(cfg->port, rxb, 0, 0, NULL, 0);
    if (err == ESP_OK)
        err = uart_param_config(cfg->port, &uc);
    if (err == ESP_OK)
        err = uart_set_pin(cfg->port, cfg->tx_gpio, cfg->rx_gpio, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "init UART%d loi: %s", cfg->port, esp_err_to_name(err));
        uart_driver_delete(cfg->port);
        return err;
    }
    /* Ngat nhan sau 10 ky tu im lang -> doc tra ve som khi het khung */
    uart_set_rx_timeout(cfg->port, 10);

    s_lock[cfg->port] = xSemaphoreCreateMutex();
    ESP_LOGI(TAG, "RS485 UART%d: tx=%d rx=%d %d baud", cfg->port, cfg->tx_gpio, cfg->rx_gpio, cfg->baud);
    return ESP_OK;
}

bool uart_bus_lock(uart_port_t port, uint32_t timeout_ms)
{
    if (port >= UART_NUM_MAX || !s_lock[port])
        return false;
    return xSemaphoreTake(s_lock[port], pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void uart_bus_unlock(uart_port_t port)
{
    if (port < UART_NUM_MAX && s_lock[port])
        xSemaphoreGive(s_lock[port]);
}

void uart_bus_flush_rx(uart_port_t port)
{
    uart_flush_input(port);
}

esp_err_t uart_bus_write(uart_port_t port, const void *data, size_t len, uint32_t timeout_ms)
{
    int n = uart_write_bytes(port, data, len);
    if (n != (int)len)
        return ESP_FAIL;
    return uart_wait_tx_done(port, pdMS_TO_TICKS(timeout_ms));
}

int uart_bus_read(uart_port_t port, void *buf, size_t len, uint32_t timeout_ms)
{
    return uart_read_bytes(port, buf, len, pdMS_TO_TICKS(timeout_ms));
}