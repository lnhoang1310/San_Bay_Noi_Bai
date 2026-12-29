/* Gui trang thai mach do len MQTT. Topic va goi tin: xem cloud_manager.h */
#include "cloud_manager.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "mqtt_client.h"

#include "device_id.h"
#include "mesure_board_manager.h"
#include "net_manage.h"

static const char *TAG = "cloud";

#define PROTO_VERSION 1
#define TASK_STACK 4096
#define TASK_PRIO 4
#define ROOT_LEN 64 /* <topic_root>/<gw_id> */
#define TOPIC_LEN (ROOT_LEN + 16)
#define PAYLOAD_LEN 256

/* event bits */
#define BIT_DIRTY_SA1 (1 << 0)
#define BIT_DIRTY_SA2 (1 << 1)
#define BIT_DIRTY_OM (1 << 2)
#define BIT_CONNECTED (1 << 3) /* vua ket noi broker -> gui het */
#define BIT_DIRTY_ALL (BIT_DIRTY_SA1 | BIT_DIRTY_SA2 | BIT_DIRTY_OM)

static cloud_config_t s_cfg;
static char s_root[ROOT_LEN];
static char s_t_status[TOPIC_LEN];
static char s_t_sa500[MBM_SA500_MAIN_COUNT][TOPIC_LEN];
static char s_t_om[TOPIC_LEN];
static char s_t_hb[TOPIC_LEN];
static char s_lwt[48];

static esp_mqtt_client_handle_t s_client;
static EventGroupHandle_t s_ev;
static volatile bool s_connected;
static bool s_started;
static cloud_status_t s_st;
static uint8_t s_conn_fail; /* loi ket noi lien tiep (bao net_manager de reset 4G neu can) */
static char s_t_cmd[TOPIC_LEN];  /* R/cmd/# */
static cloud_cmd_cb_t s_cmd_cb;
static cloud_connected_cb_t s_conn_cb;
/* Lan cuoi gui duoc goi bat ky len broker (du lieu, status, OTA, nhip tim).
 * Nhip tim chi gui khi da im lang >= heartbeat_s -> khong ton them khi dang co goi du lieu. */
static volatile int64_t s_last_tx_us;

/* ================= tien ich ================= */

static uint32_t now_ts(void)
{
    time_t t = time(NULL);
    return t > 1700000000 ? (uint32_t)t : 0; /* chua co gio thi gui 0 */
}

static uint32_t age_s(int64_t last_us)
{
    return (uint32_t)((esp_timer_get_time() - last_us) / 1000000);
}

static bool publish(const char *topic, const char *payload, int qos)
{
    if (!s_connected)
        return false;
    int id = esp_mqtt_client_publish(s_client, topic, payload, 0, qos, 1 /* retain */);
    if (id < 0)
    {
        ESP_LOGW(TAG, "gui %s loi", topic);
        return false;
    }
    s_st.published++;
    s_last_tx_us = esp_timer_get_time();
    return true;
}

/* ================= tao goi tin ================= */

static void publish_status(void)
{
    net_manager_status_t ns;
    net_manager_get_status(&ns);
    char p[PAYLOAD_LEN];
    snprintf(p, sizeof(p),
             "{\"v\":%d,\"ts\":%lu,\"online\":true,\"fw\":\"%s\",\"hw\":\"%s\",\"up\":%lu,\"rssi\":%d,\"op\":\"%s\","
             "\"heap\":%lu}",
             PROTO_VERSION, (unsigned long)now_ts(), s_cfg.fw_version ? s_cfg.fw_version : "",
             s_cfg.hw_version ? s_cfg.hw_version : "", (unsigned long)(esp_timer_get_time() / 1000000), ns.gsm.rssi,
             ns.gsm.operator_name, (unsigned long)esp_get_free_heap_size());
    publish(s_t_status, p, 1);
}

static void publish_sa500(int idx)
{
    mbm_sa500_main_t m;
    if (!mbm_sa500_get(idx, &m))
        return;
    char p[PAYLOAD_LEN];
    int n = snprintf(p, sizeof(p), "{\"v\":%d,\"ts\":%lu,\"online\":%s,\"seen\":%s", PROTO_VERSION,
                     (unsigned long)now_ts(), m.online ? "true" : "false", m.has_data ? "true" : "false");
    if (m.has_data)
    {
        n += snprintf(p + n, sizeof(p) - n, ",\"age\":%lu,\"raw\":\"", (unsigned long)age_s(m.last_ok_us));
        for (int i = 0; i < SA500_RESP_LEN && n < (int)sizeof(p) - 3; i++)
            n += snprintf(p + n, sizeof(p) - n, "%02X", m.st.raw[i]);
        n += snprintf(p + n, sizeof(p) - n, "\"");
    }
    snprintf(p + n, sizeof(p) - n, "}");
    publish(s_t_sa500[idx], p, 0);
}

static void publish_om(void)
{
    mbm_om_t m;
    if (!mbm_om_get(&m))
        return;
    char p[PAYLOAD_LEN];
    int n = snprintf(p, sizeof(p), "{\"v\":%d,\"ts\":%lu,\"online\":%s,\"seen\":%s", PROTO_VERSION,
                     (unsigned long)now_ts(), m.online ? "true" : "false", m.has_data ? "true" : "false");
    if (m.has_data)
        n += snprintf(p + n, sizeof(p) - n, ",\"age\":%lu,\"tx1\":%s,\"tx2\":%s,\"net1\":%s,\"net2\":%s",
                      (unsigned long)age_s(m.last_ok_us), m.st.tx1_on ? "true" : "false",
                      m.st.tx2_on ? "true" : "false", m.st.net1_on ? "true" : "false",
                      m.st.net2_on ? "true" : "false");
    snprintf(p + n, sizeof(p) - n, "}");
    publish(s_t_om, p, 0);
}

static void publish_boards(EventBits_t which)
{
    if (which & BIT_DIRTY_SA1)
        publish_sa500(0);
    if (which & BIT_DIRTY_SA2)
        publish_sa500(1);
    if (which & BIT_DIRTY_OM)
        publish_om();
}

/* ================= su kien MQTT ================= */

static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t e = data;
    switch ((esp_mqtt_event_id_t)id)
    {
    case MQTT_EVENT_CONNECTED:
        s_connected = true;
        s_conn_fail = 0;
        s_st.connected = true;
        s_st.connects++;
        s_st.since_us = esp_timer_get_time();
        net_manager_report_reachable();
        ESP_LOGI(TAG, "da ket noi broker, topic %s/#", s_root);
        /* lenh tu server (OTA ...): QoS1, de khong mat lenh khi mang chap chon */
        esp_mqtt_client_subscribe(s_client, s_t_cmd, 1);
        xEventGroupSetBits(s_ev, BIT_CONNECTED);
        if (s_conn_cb)
            s_conn_cb();
        break;
    case MQTT_EVENT_DATA:
    {
        /* Lenh R/cmd/<ten>. Lenh nho (< bo dem MQTT) nen khong xu ly goi bi chia nhieu phan */
        const size_t root_len = strlen(s_root);
        if (e->current_data_offset != 0 || e->data_len != e->total_data_len)
        {
            ESP_LOGW(TAG, "bo lenh qua dai (%d byte)", e->total_data_len);
            break;
        }
        if (e->topic_len > (int)(root_len + 5) && strncmp(e->topic, s_root, root_len) == 0 &&
            strncmp(e->topic + root_len, "/cmd/", 5) == 0)
        {
            char name[24];
            int n = e->topic_len - (int)root_len - 5;
            if (n <= 0 || n >= (int)sizeof(name))
                break;
            memcpy(name, e->topic + root_len + 5, n);
            name[n] = 0;
            if (e->data_len == 0)
                break; /* goi rong = xoa retain */
            ESP_LOGI(TAG, "nhan lenh '%s' (%d byte)", name, e->data_len);
            if (s_cmd_cb)
                s_cmd_cb(name, e->data, e->data_len);
        }
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        if (s_connected)
        {
            s_st.disconnects++;
            s_st.since_us = esp_timer_get_time();
            ESP_LOGW(TAG, "mat ket noi broker");
        }
        s_connected = false;
        s_st.connected = false;
        break;
    case MQTT_EVENT_ERROR:
        if (e->error_handle && e->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT)
        {
            ESP_LOGW(TAG, "loi ket noi broker (esp_err 0x%x, sock errno %d)", e->error_handle->esp_tls_last_esp_err,
                     e->error_handle->esp_transport_sock_errno);
            /* 4G bao co mang nhung khong toi duoc server: bao net_manager (3 lan -> reset module 4G) */
            if (++s_conn_fail >= 3)
            {
                s_conn_fail = 0;
                if (net_manager_is_online())
                    net_manager_report_unreachable();
            }
        }
        else if (e->error_handle && e->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED)
            ESP_LOGE(TAG, "broker tu choi ket noi (ma %d) - kiem tra user/password",
                     e->error_handle->connect_return_code);
        break;
    default:
        break;
    }
}

/* ================= task gui ================= */

static void cloud_task(void *arg)
{
    const int64_t refresh_us = (int64_t)s_cfg.refresh_s * 1000000;
    const int64_t status_us = (int64_t)s_cfg.status_s * 1000000;
    const int64_t hb_us = (int64_t)s_cfg.heartbeat_s * 1000000;
    int64_t last_refresh = 0, last_status = 0;

    for (;;)
    {
        EventBits_t b = xEventGroupWaitBits(s_ev, BIT_DIRTY_ALL | BIT_CONNECTED, pdTRUE, pdFALSE, pdMS_TO_TICKS(250));
        const int64_t now = esp_timer_get_time();

        if (!s_connected)
        {
            if (b & BIT_DIRTY_ALL)
                s_st.dropped++; /* thoi gian thuc: mat ket noi thi bo, ket noi lai se gui trang thai moi nhat */
            continue;
        }

        if (b & BIT_CONNECTED)
        {
            publish_status();
            publish_boards(BIT_DIRTY_ALL);
            last_status = last_refresh = now;
            continue;
        }

        if (b & BIT_DIRTY_ALL)
            publish_boards(b & BIT_DIRTY_ALL);

        if (now - last_refresh >= refresh_us)
        {
            publish_boards(BIT_DIRTY_ALL);
            last_refresh = now;
        }
        if (now - last_status >= status_us)
        {
            publish_status();
            last_status = now;
        }

        /* Nhip tim: chi gui khi da heartbeat_s giay khong co goi nao khac (phan mem tinh moi goi moi la
         * gateway con song). Dang gui du lieu lien tuc thi khong co nhip tim nao -> do ton 4G. */
        if (hb_us > 0 && esp_timer_get_time() - s_last_tx_us >= hb_us)
        {
            char p[48];
            snprintf(p, sizeof(p), "{\"up\":%lu}", (unsigned long)(esp_timer_get_time() / 1000000));
            if (esp_mqtt_client_publish(s_client, s_t_hb, p, 0, 0, 0) >= 0)
            {
                s_st.published++;
                s_last_tx_us = esp_timer_get_time();
            }
        }
    }
}

/* ================= API ================= */

esp_err_t cloud_manager_init(const cloud_config_t *cfg)
{
    if (!cfg || !cfg->broker_uri || !cfg->topic_root)
        return ESP_ERR_INVALID_ARG;
    if (s_ev)
        return ESP_ERR_INVALID_STATE;
    s_cfg = *cfg;
    if (!s_cfg.keepalive_s)
        s_cfg.keepalive_s = 60;
    if (!s_cfg.refresh_s)
        s_cfg.refresh_s = 10;
    if (!s_cfg.status_s)
        s_cfg.status_s = 60;
    if (s_cfg.heartbeat_s < 0)
        s_cfg.heartbeat_s = 0;
    const char *gw = s_cfg.gw_id ? s_cfg.gw_id : device_id_get();

    if (snprintf(s_root, sizeof(s_root), "%s/%s", s_cfg.topic_root, gw) >= (int)sizeof(s_root))
    {
        ESP_LOGE(TAG, "topic_root qua dai");
        return ESP_ERR_INVALID_ARG;
    }
    snprintf(s_t_status, sizeof(s_t_status), "%s/status", s_root);
    for (int i = 0; i < MBM_SA500_MAIN_COUNT; i++)
        snprintf(s_t_sa500[i], sizeof(s_t_sa500[i]), "%s/sa500/%d", s_root, i + 1);
    snprintf(s_t_om, sizeof(s_t_om), "%s/om", s_root);
    snprintf(s_t_hb, sizeof(s_t_hb), "%s/hb", s_root);
    snprintf(s_t_cmd, sizeof(s_t_cmd), "%s/cmd/#", s_root);
    snprintf(s_lwt, sizeof(s_lwt), "{\"v\":%d,\"online\":false}", PROTO_VERSION);

    static char client_id[32];
    snprintf(client_id, sizeof(client_id), "gw-%s", gw);

    const bool tls = strncmp(s_cfg.broker_uri, "mqtts://", 8) == 0 || strncmp(s_cfg.broker_uri, "wss://", 6) == 0;
    esp_mqtt_client_config_t mc = {
        .broker.address.uri = s_cfg.broker_uri,
        .credentials.client_id = client_id,
        .credentials.username = (s_cfg.username && s_cfg.username[0]) ? s_cfg.username : NULL,
        .credentials.authentication.password = (s_cfg.password && s_cfg.password[0]) ? s_cfg.password : NULL,
        .session.keepalive = s_cfg.keepalive_s,
        .session.disable_clean_session = false,
        .session.last_will = {
            .topic = s_t_status,
            .msg = s_lwt,
            .msg_len = 0,
            .qos = 1,
            .retain = 1,
        },
        .network.reconnect_timeout_ms = 5000,
        .network.timeout_ms = 10000,
        .task.stack_size = 6144,
    };
    if (tls)
        mc.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;

    s_client = esp_mqtt_client_init(&mc);
    if (!s_client)
        return ESP_FAIL;
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, on_mqtt, NULL);

    s_ev = xEventGroupCreate();
    if (xTaskCreatePinnedToCore(cloud_task, "cloud", TASK_STACK, NULL, TASK_PRIO, NULL, 0) != pdPASS)
        return ESP_ERR_NO_MEM;

    ESP_LOGI(TAG, "broker %s%s, topic %s/#, lam moi %ds", s_cfg.broker_uri, tls ? " (TLS)" : "", s_root,
             s_cfg.refresh_s);
    return ESP_OK;
}

void cloud_manager_network_online(void)
{
    if (!s_client)
        return;
    if (!s_started)
    {
        if (esp_mqtt_client_start(s_client) == ESP_OK)
            s_started = true;
    }
    else if (!s_connected)
        esp_mqtt_client_reconnect(s_client); /* co mang lai -> thu ngay, khong cho het reconnect_timeout */
}

void cloud_manager_notify_sa500(int idx)
{
    if (s_ev && idx >= 0 && idx < MBM_SA500_MAIN_COUNT)
        xEventGroupSetBits(s_ev, idx == 0 ? BIT_DIRTY_SA1 : BIT_DIRTY_SA2);
}

void cloud_manager_notify_om(void)
{
    if (s_ev)
        xEventGroupSetBits(s_ev, BIT_DIRTY_OM);
}

void cloud_manager_get_status(cloud_status_t *out)
{
    *out = s_st;
    out->connected = s_connected;
}

void cloud_manager_set_cmd_cb(cloud_cmd_cb_t cb)
{
    s_cmd_cb = cb;
}

void cloud_manager_set_connected_cb(cloud_connected_cb_t cb)
{
    s_conn_cb = cb;
}

bool cloud_manager_is_connected(void)
{
    return s_connected;
}

bool cloud_manager_publish(const char *suffix, const char *payload, int qos, bool retain)
{
    if (!s_connected || !suffix || !payload)
        return false;
    char topic[TOPIC_LEN];
    snprintf(topic, sizeof(topic), "%s/%s", s_root, suffix);
    if (esp_mqtt_client_publish(s_client, topic, payload, 0, qos, retain ? 1 : 0) < 0)
        return false;
    s_st.published++;
    s_last_tx_us = esp_timer_get_time();
    return true;
}

const char *cloud_manager_topic_root(void)
{
    return s_root;
}