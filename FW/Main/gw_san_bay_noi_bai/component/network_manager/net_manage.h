#ifndef __NET_MANAGE_H__
#define __NET_MANAGE_H__

/*
 * Quan ly mang cua gateway: CHI dung 4G (SIM A7680C). WiFi chi bat AP de nap firmware (net_update_fw),
 * khong dung WiFi / Ethernet de ra Internet.
 *
 *   - Phat su kien NETMGR_EVENT_ONLINE / OFFLINE (esp_event, base NETMGR_EVENT).
 *   - cloud_manager bao reachable / unreachable:
 *       unreachable lien tiep NET_MGR_UNREACHABLE_RESTART lan -> reset module 4G, ket noi lai.
 *   - Mat mang lien tuc qua NET_MGR_OFFLINE_REBOOT_MIN phut -> khoi dong lai ca mach (0 = tat).
 */

#include "esp_event.h"
#include "esp_netif.h"
#include "net_gsm.h"
#include <stdbool.h>

ESP_EVENT_DECLARE_BASE(NETMGR_EVENT);

typedef enum
{
    NETMGR_EVENT_ONLINE = 0, /* data = esp_netif_t* (PPP) */
    NETMGR_EVENT_OFFLINE,
} netmgr_event_id_t;

#define NET_MGR_UNREACHABLE_RESTART 3
#define NET_MGR_OFFLINE_REBOOT_MIN 30

typedef struct
{
    bool online;
    uint32_t online_since_s;  /* giay (tu luc khoi dong) luc len mang lan gan nhat */
    uint32_t offline_since_s; /* giay luc mat mang lan gan nhat */
    uint32_t restarts;        /* so lan reset module do khong toi duoc server */
    net_gsm_status_t gsm;
} net_manager_status_t;

/* Khoi tao + chay 4G. Goi sau esp_netif_init() + esp_event_loop_create_default() */
esp_err_t net_manager_init(const net_gsm_config_t *gsm_cfg);

bool net_manager_is_online(void);
esp_netif_t *net_manager_get_default_netif(void);
void net_manager_get_status(net_manager_status_t *out);

/* cloud_manager bao: co IP nhung khong toi duoc server (DNS / TCP loi) */
void net_manager_report_unreachable(void);
/* cloud_manager bao: da ket noi server */
void net_manager_report_reachable(void);

#endif
