#ifndef __OTA_H__
#define __OTA_H__

/*
 * Nap firmware gateway tu xa (OTA qua server).
 * Server gui lenh qua MQTT, gateway tu tai file .bin qua HTTP(S) bang 4G, kiem tra roi nap.
 *
 * ======================= TOPIC (R = <topic_root>/<gw_id>) =======================
 *  R/cmd/ota   server -> gw   QoS1, KHONG retain   lenh nap firmware
 *  R/ota       gw -> server   QoS1, retain         tien trinh / ket qua (lan cuoi)
 *
 * ======================= LENH R/cmd/ota =======================
 *  {"v":1,"id":"20261225-01","url":"https://files.example.vn/gw/gw_san_bay_noi_bai.bin",
 *   "ver":"1.0.1","size":1180000,"sha256":"<64 hex chu thuong>","force":false,"sig":"<64 hex>"}
 *
 *   id      ma lenh (<= 31 ky tu), moi lan nap 1 ma MOI. Gateway nho ma cuoi, gui lai ma cu -> bo qua
 *   url     duong dan file .bin (build/gw_san_bay_noi_bai.bin). http:// chi dung duoc khi OTA_ALLOW_HTTP = 1
 *   ver     phien ban trong file (PROJECT_VER / APP_FW_VERSION) - phai khop file tai ve
 *   size    so byte file .bin
 *   sha256  SHA-256 cua ca file .bin
 *   force   true = cho nap ca khi trung phien ban dang chay
 *   sig     HMAC-SHA256 (khoa OTA_HMAC_KEY, chung voi server) cua chuoi:
 *             id|url|ver|size|sha256|force      (force = 1 hoac 0)
 *           vd: "20261225-01|https://.../gw.bin|1.0.1|1180000|9f86d0...|0"
 *
 * ======================= TRANG THAI R/ota =======================
 *  {"v":1,"id":"20261225-01","state":"downloading","pct":45,"fw":"1.0.0","ver":"1.0.1","err":""}
 *   state:
 *     accepted     lenh hop le, bat dau tai
 *     downloading  dang tai + ghi flash (pct 0..100, bao moi 10%)
 *     verifying    kiem tra SHA-256
 *     rebooting    nap xong, khoi dong lai vao firmware moi
 *     success      firmware moi da chay va ket noi lai duoc server -> da xac nhan (fw = phien ban moi)
 *     failed       loi khi tai / kiem tra, hoac firmware moi khong ket noi duoc server -> quay ve ban cu
 *     rejected     lenh sai (chu ky, thieu truong, trung ma, trung phien ban, dang nap...)
 *   err: mo ta loi (tieng Viet khong dau)
 *
 * ======================= AN TOAN =======================
 *  - Chi nhan lenh co chu ky HMAC dung -> nguoi khac tren broker (nhat la HiveMQ cong cong) khong ra lenh duoc
 *  - Kiem tra SHA-256 ca file + ten project + chip trong file truoc khi doi phan vung khoi dong
 *  - Firmware moi o trang thai cho xac nhan: phai ket noi duoc server trong OTA_VERIFY_TIMEOUT_S,
 *    neu khong gateway tu khoi dong lai -> bootloader quay ve firmware cu (bao "failed")
 */

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        const char *hmac_key;     /* khoa chung voi server (OTA_HMAC_KEY) */
        bool allow_http;          /* cho phep url http:// (chi de test) */
        int verify_timeout_s;     /* firmware moi phai ket noi server trong chung nay giay, 0 = 300 */
    } ota_config_t;

    /* Goi sau cloud_manager_init(). Dang ky nhan lenh R/cmd/ota va xu ly xac nhan firmware moi */
    esp_err_t ota_init(const ota_config_t *cfg);

    /* Dang nap tu server (trang nap FW qua AP phai tu choi trong luc nay) */
    bool ota_in_progress(void);

    /* Firmware dang chay la ban vua nap tu server va dang cho xac nhan -> ota.c tu xac nhan,
     * main khong xac nhan theo bo dem 60 s */
    bool ota_remote_pending_verify(void);

#ifdef __cplusplus
}
#endif

#endif