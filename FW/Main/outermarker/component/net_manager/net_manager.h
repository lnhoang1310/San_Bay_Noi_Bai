#ifndef __NET_MANAGER_H__
#define __NET_MANAGER_H__

/*
 * Mach Outer Marker khong ra Internet: chi co WiFi AP de nap firmware / xem trang thai (net_update_fw).
 * Goi sau nvs_flash_init(), esp_netif_init(), esp_event_loop_create_default().
 */

#include "esp_err.h"
#include "net_update_fw.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    esp_err_t net_manager_start(const net_update_fw_config_t *cfg);

    bool net_manager_ap_running(void);
    int net_manager_ap_clients(void);

#ifdef __cplusplus
}
#endif

#endif