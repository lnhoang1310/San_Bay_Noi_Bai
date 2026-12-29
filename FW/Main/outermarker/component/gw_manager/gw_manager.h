#ifndef __GW_MANAGER_H__
#define __GW_MANAGER_H__

/*
 * Giao tiep voi gateway qua RS485 (mach OM la slave, dia chi 0xB1, khung xem gw_protocol.h).
 * Nhan lenh hoi -> tra trang thai ON/OFF cua 2 LED may phat va 2 cong tac СЕТЬ I / II.
 */

#include "esp_err.h"
#include "driver/uart.h"
#include "gw_protocol.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        uart_port_t uart_num;
        int tx_gpio;
        int rx_gpio;
        int baud;
        uint32_t link_timeout_ms; /* khong co lenh hoi trong chung nay ms -> mat ket noi */
    } gw_manager_config_t;

    typedef struct
    {
        bool online;
        uint32_t requests;    /* so lenh hoi hop le da nhan */
        uint32_t nacks;       /* lenh khong hieu */
        int64_t last_rx_us;   /* esp_timer_get_time() lan nhan lenh cuoi */
    } gw_link_status_t;

    /* Bao doi trang thai ket noi (online / offline) */
    typedef void (*gw_link_cb_t)(bool online);

    esp_err_t gw_manager_init(const gw_manager_config_t *cfg, gw_link_cb_t link_cb);

    void gw_manager_get_status(gw_link_status_t *out);

#ifdef __cplusplus
}
#endif

#endif