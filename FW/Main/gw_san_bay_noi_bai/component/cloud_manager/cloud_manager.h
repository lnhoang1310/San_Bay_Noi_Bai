#ifndef __CLOUD_MANAGER_H__
#define __CLOUD_MANAGER_H__

/*
 * Gui trang thai cac mach do len server MQTT (qua 4G).
 * Giam sat thoi gian thuc: chi gui trang thai MOI NHAT. Mat mang -> bo, co mang lai -> gui lai toan bo.
 *
 * ======================= TOPIC (R = <topic_root>/<gw_id>) =======================
 *  gw_id = 12 ky tu hex MAC cua gateway (device_id_get()), vd "A0B1C2D3E4F5"
 *
 *  R/status      retain, QoS1   trang thai gateway. Khi mat ket noi broker tu phat LWT {"online":false}
 *  R/sa500/1     retain, QoS0   SA500 may tren (Main 0xA1)
 *  R/sa500/2     retain, QoS0   SA500 may duoi (Main 0xA2)
 *  R/om          retain, QoS0   mach do Outer Marker
 *  R/hb          KHONG retain, QoS0   nhip tim moi heartbeat_s giay: {"up":<giay chay>}
 *                -> phan mem mat nhip vai giay la biet gateway / duong 4G hong ngay (khong cho LWT)
 *  R/ota         retain, QoS1   tien trinh / ket qua OTA tu server (xem ota.h)
 *  R/cmd/ota     server -> gw, QoS1, KHONG retain: lenh nap firmware (xem ota.h)
 *
 *  Gui khi: vua ket noi broker (gui het), trang thai thay doi (gui ngay),
 *           va lam moi dinh ky: mach do moi refresh_s giay, status moi status_s giay.
 *  Retain -> phan mem vua ket noi la co ngay trang thai cuoi.
 *
 * ======================= GOI TIN (JSON UTF-8, 1 dong) =======================
 *  Truong chung:
 *    "v"      phien ban goi tin (= 1)
 *    "ts"     gio gateway luc gui, Unix giay (0 = chua co gio)
 *
 *  R/status:
 *    {"v":1,"ts":1766400000,"online":true,"fw":"1.0.0","hw":"Gateway_V2","up":3600,
 *     "rssi":22,"op":"Viettel","heap":180000}
 *    LWT: {"v":1,"online":false}
 *      up   = thoi gian chay (giay); rssi = song 4G 0..31 (99 = khong ro)
 *
 *  R/sa500/N:
 *    {"v":1,"ts":1766400000,"online":true,"seen":true,"age":0,"raw":"AA80A1960AC5..."}
 *      online = mach dang tra loi (mat 3 lan hoi lien tiep -> false)
 *      seen   = tung nhan duoc khung tu luc gateway khoi dong (false -> khong co "raw")
 *      age    = so giay tu khung hop le cuoi
 *      raw    = khung 16 byte goc tu Main (32 ky tu hex) - phan mem giai ma giong het giao thuc SA500
 *
 *  R/om:
 *    {"v":1,"ts":1766400000,"online":true,"seen":true,"age":0,"tx1":true,"tx2":false,"net1":true,"net2":false}
 *      tx1 / tx2   = LED may phat I / II dang ON
 *      net1 / net2 = cong tac СЕТЬ I / СЕТЬ II (hop nho) o ВКЛ.
 */

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        const char *broker_uri; /* "mqtt://host:1883" hoac "mqtts://host:8883" (TLS, kiem tra chung chi bang CA bundle) */
        const char *username;   /* NULL / "" = khong dang nhap */
        const char *password;
        const char *topic_root; /* vd "noibai_nav" */
        const char *gw_id;      /* NULL = device_id_get() */
        const char *fw_version;
        const char *hw_version;
        int keepalive_s;        /* 0 = 60 */
        int refresh_s;          /* chu ky lam moi trang thai mach do, 0 = 10 */
        int status_s;           /* chu ky gui R/status, 0 = 60 */
        int heartbeat_s;        /* chu ky gui R/hb, 0 = tat */
    } cloud_config_t;

    typedef struct
    {
        bool connected;
        uint32_t connects;      /* so lan ket noi broker thanh cong */
        uint32_t disconnects;
        uint32_t published;     /* so goi da gui */
        uint32_t dropped;       /* so lan co thay doi nhung dang mat ket noi -> bo */
        int64_t since_us;       /* esp_timer luc ket noi / mat ket noi gan nhat */
    } cloud_status_t;

    /* Lenh tu server: topic R/cmd/<name>. Goi tu task MQTT -> xu ly nhanh, khong block */
    typedef void (*cloud_cmd_cb_t)(const char *name, const char *data, int len);
    /* Goi moi khi ket noi broker thanh cong (tu task MQTT) */
    typedef void (*cloud_connected_cb_t)(void);

    /* Tao client + task. Chua ket noi cho den khi co mang (cloud_manager_network_online). */
    esp_err_t cloud_manager_init(const cloud_config_t *cfg);

    /* Goi khi 4G co mang (NETMGR_EVENT_ONLINE): lan dau -> bat dau ket noi, cac lan sau -> ket noi lai ngay */
    void cloud_manager_network_online(void);

    /* Bao co thay doi (goi tu callback mach do, khong block) */
    void cloud_manager_notify_sa500(int idx);
    void cloud_manager_notify_om(void);

    void cloud_manager_get_status(cloud_status_t *out);
    const char *cloud_manager_topic_root(void); /* "<topic_root>/<gw_id>" */

    void cloud_manager_set_cmd_cb(cloud_cmd_cb_t cb);
    void cloud_manager_set_connected_cb(cloud_connected_cb_t cb);
    bool cloud_manager_is_connected(void);
    /* Gui "<topic_root>/<gw_id>/<suffix>". false neu dang mat ket noi */
    bool cloud_manager_publish(const char *suffix, const char *payload, int qos, bool retain);

#ifdef __cplusplus
}
#endif

#endif