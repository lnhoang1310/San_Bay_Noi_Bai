#ifndef __UART_BUS_H__
#define __UART_BUS_H__

/*
 * Cong RS485 qua module cach ly TD301M485 (tu dao chieu, KHONG co chan DE/RE) -> dung nhu UART thuong.
 * Moi cong co mutex: nhieu task cung hoi tren 1 bus thi lock / unlock quanh 1 lan hoi-dap.
 */

#include "esp_err.h"
#include "driver/uart.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        uart_port_t port;
        int tx_gpio;
        int rx_gpio;
        int baud;
        uart_parity_t parity;    /* UART_PARITY_DISABLE */
        uart_stop_bits_t stop;   /* UART_STOP_BITS_1 */
        size_t rx_buffer_size;   /* 0 = 1024 */
    } uart_bus_config_t;

    esp_err_t uart_bus_init(const uart_bus_config_t *cfg);

    bool uart_bus_lock(uart_port_t port, uint32_t timeout_ms);
    void uart_bus_unlock(uart_port_t port);

    /* Bo du lieu cu con trong bo dem nhan */
    void uart_bus_flush_rx(uart_port_t port);

    /* Gui va cho gui xong (byte cuoi da ra khoi chan TX) */
    esp_err_t uart_bus_write(uart_port_t port, const void *data, size_t len, uint32_t timeout_ms);

    /* Doc toi da len byte trong timeout_ms. Tra so byte doc duoc (0 = het gio, <0 = loi) */
    int uart_bus_read(uart_port_t port, void *buf, size_t len, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif