#ifndef __NET_UPDATE_FW_H__
#define __NET_UPDATE_FW_H__

/*
 * WiFi AP rieng de nap firmware + xem trang thai, KHONG dung WiFi ra Internet.
 *   - Dien thoai / laptop vao WiFi cua gateway -> trang tu mo (captive portal: DNS tra moi ten mien ve
 *     IP cua AP), hoac go http://192.168.4.1
 *   - Trang update_fw.html (nhung vao firmware) goi:
 *       GET  /api/status                  trang thai thiet bi + phan rieng cua ung dung (khong can dang nhap)
 *       POST /api/login   {"password"}    -> {"ok":true,"token":".."} (sai 5 lan -> khoa 60 giay)
 *       POST /api/ota     (X-Token, body = file .bin)  nap firmware vao phan vung OTA con lai, xong tu khoi dong lai
 *       POST /api/reboot  (X-Token)
 *   - Firmware nap vao phai cung ten project (chong nap nham firmware cua mach khac).
 *   - Token song 15 phut ke tu lan dung cuoi, chi 1 token mot luc.
 */

#include "esp_err.h"
#include <stdbool.h>

struct cJSON;

typedef struct
{
    const char *ssid_prefix;    /* SSID = prefix + 4 ky tu cuoi MAC */
    const char *ap_password;    /* >= 8 ky tu (WPA2) */
    const char *admin_password; /* mat khau trang web */
    int channel;
    const char *fw_version;
    const char *hw_version;
    int auto_off_min; /* 0 = AP bat lien tuc */
    /* Them truong rieng vao JSON /api/status (goi tu task httpd) */
    void (*status_cb)(struct cJSON *root);
    /* Bao AP bat / tat (goi tu task event) */
    void (*ap_state_cb)(bool running);
    /* POST /api/config (can dang nhap quan tri): ung dung doc JSON req, tra true/false + thong bao msg.
     * NULL = khong co trang cau hinh */
    bool (*config_cb)(const struct cJSON *req, char *msg, size_t msg_len);
} net_update_fw_config_t;

/* Goi sau esp_netif_init(), esp_event_loop_create_default(), nvs_flash_init() */
esp_err_t net_update_fw_start(const net_update_fw_config_t *cfg);

/* Dang nap firmware (de cac task khac tranh ghi flash / reset) */
bool net_update_fw_in_progress(void);

/* AP dang phat */
bool net_update_fw_ap_running(void);

/* So may dang vao AP */
int net_update_fw_clients(void);

#endif