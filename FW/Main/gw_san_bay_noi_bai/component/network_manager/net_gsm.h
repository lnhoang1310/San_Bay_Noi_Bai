#ifndef _NET_GSM_H_
#define _NET_GSM_H_

/*
 * Ket noi 4G qua module SIM A7680C (UART + PPP, thu vien esp_modem).
 * Task rieng chay vong: reset module -> cho song -> doc IMEI/nha mang -> vao DATA mode -> cho PPP co IP
 * -> giu ket noi den khi mat IP / net_gsm_restart() -> dong phien, reset module, lam lai (gian cach tang dan).
 */

#include "esp_err.h"
#include "esp_netif.h"
#include <stdbool.h>

typedef struct
{
    int uart_num;
    int tx_gpio;
    int rx_gpio;
    int reset_gpio;  /* -1 = khong co. Muc 1 = giu RESET module (qua transistor) */
    int pwrkey_gpio; /* -1 = khong co */
    const char *apn;
} net_gsm_config_t;

typedef struct
{
    bool connected;   /* PPP dang co IP */
    int rssi;         /* CSQ 0..31 (99 = khong biet), doc luc mo phien */
    char imei[20];
    char iccid[24];
    char operator_name[32];
    esp_ip4_addr_t ip;
    uint32_t sessions; /* so lan PPP len thanh cong tu luc khoi dong */
    uint32_t failures; /* so lan mo phien that bai */
} net_gsm_status_t;

/* up = true: PPP vua co IP; false: vua mat */
typedef void (*net_gsm_state_cb_t)(bool up, esp_netif_t *netif);

esp_err_t net_gsm_init(const net_gsm_config_t *cfg);
void net_gsm_set_state_cb(net_gsm_state_cb_t cb);
void net_gsm_start(void);
void net_gsm_stop(void);

/* Yeu cau dong phien + reset module + ket noi lai (vd: co IP nhung khong toi duoc server) */
void net_gsm_restart(void);

esp_netif_t *net_gsm_get_netif(void);
void net_gsm_get_status(net_gsm_status_t *out);

#endif
