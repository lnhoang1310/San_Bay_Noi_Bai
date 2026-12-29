#include "app_config.h"

#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "device_id.h"
#include "ntp_time.h"
#include "rtc_pcf8563.h"
#include "fram.h"
#include "sd_card.h"
#include "net_manage.h"
#include "net_update_fw.h"
#include "mesure_board_manager.h"
#include "indicator.h"
#include "cloud_manager.h"
#include "ota.h"
#include "cJSON.h"

static const char *TAG = "main";

/* Firmware moi chay on dinh chung nay giay -> xac nhan, khong quay ve ban cu */
#define OTA_CONFIRM_AFTER_S 60

static void init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}


/* FRAM + the SD: chi khoi tao de kiem tra phan cung, chua dung cho chuc nang nao */
static void on_sd_event(sd_card_event_t ev, void *ctx)
{
    static const char *names[] = {"MOUNTED", "REMOVED", "MOUNT_FAILED", "IO_ERROR"};
    ESP_LOGI(TAG, "the SD: %s", (unsigned)ev < 4 ? names[ev] : "?");
}

static void init_peripherals(void)
{
    const fram_config_t fcfg = {
        .i2c_port = FRAM_I2C_PORT,
        .sda_gpio = FRAM_SDA_GPIO,
        .scl_gpio = FRAM_SCL_GPIO,
        .i2c_addr_7bit = FRAM_I2C_ADDR,
    };
    if (fram_init(&fcfg) != ESP_OK)
        ESP_LOGE(TAG, "FRAM loi (kiem tra chip / day I2C IO8-IO18)");

    const sd_card_config_t scfg = {
        .host = SD_SPI_HOST,
        .cs_gpio = SD_CS_GPIO,
        .sck_gpio = SD_SCK_GPIO,
        .mosi_gpio = SD_MOSI_GPIO,
        .miso_gpio = SD_MISO_GPIO,
        .cd_gpio = SD_CD_GPIO,
        .cd_active_level = SD_CD_ACTIVE_LEVEL,
        .mount_point = SD_MOUNT_POINT,
    };
    sd_card_set_event_cb(on_sd_event, NULL);
    if (sd_card_init(&scfg) != ESP_OK)
        ESP_LOGE(TAG, "khoi tao the SD loi");
}

/* ================= Mach do RS485 + LED bao ket noi ================= */
enum
{
    LED_SA500 = 0, /* D24 */
    LED_OM,        /* D8 */
    LED_COUNT
};

static void on_sa500(mbm_sa500_event_t ev, int idx, const mbm_sa500_main_t *m, void *ctx)
{
    if (ev == MBM_SA500_EVT_POLLED)
        return; /* khong doi: cloud tu lam moi dinh ky */
    cloud_manager_notify_sa500(idx); /* doi du lieu / ket noi -> gui server ngay */
    if (ev != MBM_SA500_EVT_ONLINE && ev != MBM_SA500_EVT_OFFLINE)
        return;
    /* D24 nhay khi con it nhat 1 Main SA500 tra loi */
    bool any = false;
    for (int i = 0; i < MBM_SA500_MAIN_COUNT; i++)
    {
        mbm_sa500_main_t s;
        if (mbm_sa500_get(i, &s) && s.online)
            any = true;
    }
    indicator_set_active(LED_SA500, any);
}

static void on_om(mbm_om_event_t ev, const mbm_om_t *m, void *ctx)
{
    if (ev == MBM_OM_EVT_POLLED)
        return;
    cloud_manager_notify_om();
    if (ev == MBM_OM_EVT_ONLINE || ev == MBM_OM_EVT_OFFLINE)
        indicator_set_active(LED_OM, m->online); /* D8 */
}

/* Trang web nap FW: them tinh trang ket noi mach do */
static void add_link(cJSON *o, bool online, bool seen, int64_t last_ok_us)
{
    cJSON_AddBoolToObject(o, "online", online);
    cJSON_AddBoolToObject(o, "seen", seen);
    cJSON_AddNumberToObject(o, "ago", seen ? (double)((esp_timer_get_time() - last_ok_us) / 1000000) : 0);
}

static void web_status(cJSON *root)
{
    cJSON *b = cJSON_AddObjectToObject(root, "boards");
    cJSON *sa = cJSON_AddArrayToObject(b, "sa500");
    for (int i = 0; i < MBM_SA500_MAIN_COUNT; i++)
    {
        mbm_sa500_main_t m = {0};
        mbm_sa500_get(i, &m);
        cJSON *o = cJSON_CreateObject();
        add_link(o, m.online, m.has_data, m.last_ok_us);
        cJSON_AddItemToArray(sa, o);
    }
    mbm_om_t om = {0};
    mbm_om_get(&om);
    cJSON *o = cJSON_AddObjectToObject(b, "om");
    add_link(o, om.online, om.has_data, om.last_ok_us);
    cJSON_AddBoolToObject(o, "tx1", om.st.tx1_on);
    cJSON_AddBoolToObject(o, "tx2", om.st.tx2_on);
    cJSON_AddBoolToObject(o, "net1", om.st.net1_on);
    cJSON_AddBoolToObject(o, "net2", om.st.net2_on);

    cloud_status_t cs;
    cloud_manager_get_status(&cs);
    cJSON *c = cJSON_AddObjectToObject(root, "cloud");
    cJSON_AddBoolToObject(c, "connected", cs.connected);
    cJSON_AddStringToObject(c, "broker", MQTT_BROKER_URI);
    cJSON_AddStringToObject(c, "topic", cloud_manager_topic_root());
    cJSON_AddNumberToObject(c, "since", cs.since_us ? (double)((esp_timer_get_time() - cs.since_us) / 1000000) : 0);
    cJSON_AddNumberToObject(c, "sent", cs.published);
}

static void init_cloud(void)
{
    const cloud_config_t cfg = {
        .broker_uri = MQTT_BROKER_URI,
        .username = MQTT_USERNAME,
        .password = MQTT_PASSWORD,
        .topic_root = MQTT_TOPIC_ROOT,
        .fw_version = APP_FW_VERSION,
        .hw_version = APP_HW_VERSION,
        .keepalive_s = MQTT_KEEPALIVE_S,
        .refresh_s = MQTT_REFRESH_S,
        .status_s = MQTT_STATUS_S,
        .heartbeat_s = MQTT_HEARTBEAT_S,
    };
    if (cloud_manager_init(&cfg) != ESP_OK)
    {
        ESP_LOGE(TAG, "khoi tao MQTT loi");
        return;
    }

    const ota_config_t ocfg = {
        .hmac_key = OTA_HMAC_KEY,
        .allow_http = OTA_ALLOW_HTTP,
        .verify_timeout_s = OTA_VERIFY_TIMEOUT_S,
    };
    ota_init(&ocfg);
}

static void init_measure_boards(void)
{
    const indicator_led_config_t leds[LED_COUNT] = {
        [LED_SA500] = {"led_sa500", LED_SA500_GPIO, LED_SA500_ACTIVE_LEVEL, LED_SA500_MIN_MS, LED_SA500_MAX_MS},
        [LED_OM] = {"led_om", LED_OM_GPIO, LED_OM_ACTIVE_LEVEL, LED_OM_MIN_MS, LED_OM_MAX_MS},
    };
    if (indicator_init(leds, LED_COUNT) != ESP_OK)
        ESP_LOGE(TAG, "khoi tao LED bao ket noi loi");

    const mbm_config_t cfg = {
        .uart_num = RS485_UART_NUM,
        .tx_gpio = RS485_TX_GPIO,
        .rx_gpio = RS485_RX_GPIO,
        .baud = RS485_BAUD,
        .sa500_poll_period_ms = SA500_POLL_PERIOD_MS,
        .sa500_resp_timeout_ms = SA500_RESP_TIMEOUT_MS,
        .sa500_offline_after = SA500_OFFLINE_AFTER,
        .sa500_crc = SA500_CRC_MODE,
        .om_enable = OM_ENABLE,
        .om_resp_timeout_ms = OM_RESP_TIMEOUT_MS,
        .om_offline_after = OM_OFFLINE_AFTER,
    };
    mbm_set_sa500_cb(on_sa500, NULL);
    mbm_set_om_cb(on_om, NULL);
    if (mbm_init(&cfg) != ESP_OK)
        ESP_LOGE(TAG, "khoi tao RS485 / mach do loi");
}

static void init_time(void)
{
    const rtc_pcf8563_config_t rcfg = {
        .i2c_port = RTC_I2C_PORT,
        .sda_gpio = RTC_SDA_GPIO,
        .scl_gpio = RTC_SCL_GPIO,
    };
    if (rtc_pcf8563_init(&rcfg) != ESP_OK)
        ESP_LOGE(TAG, "RTC PCF8563 loi");
    ntp_time_init(); /* lay gio tu RTC neu con pin */
}

static void on_net_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == NETMGR_EVENT_ONLINE)
    {
        ntp_time_start_sync();
        cloud_manager_network_online();
    }
}

/* Firmware moi (sau OTA) o trang thai "cho xac nhan": chay on OTA_CONFIRM_AFTER_S giay -> xac nhan.
 * Neu bi reset truoc do (crash / treo watchdog) bootloader tu quay ve firmware cu. */
static void ota_confirm_cb(void *arg)
{
    if (ota_remote_pending_verify())
        return; /* nap tu server: ota.c xac nhan khi ket noi lai duoc server */
    esp_ota_img_states_t st;
    const esp_partition_t *run = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY)
    {
        if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK)
            ESP_LOGW(TAG, "firmware moi chay on dinh -> da xac nhan (%s)", run->label);
    }
}

static void stats_task(void *arg)
{
    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(5 * 60 * 1000));
        net_manager_status_t n;
        net_manager_get_status(&n);
        ESP_LOGI(TAG, "4G %s rssi=%d | heap %lu (min %lu) | PSRAM %lu", n.online ? "ON" : "OFF", n.gsm.rssi,
                 (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size(),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        for (int i = 0; i < MBM_SA500_MAIN_COUNT; i++)
        {
            mbm_sa500_main_t m;
            if (mbm_sa500_get(i, &m))
                ESP_LOGI(TAG, "SA500 Main%d %s | ok %lu, khong tra loi %lu, sai khung %lu", i + 1,
                         m.online ? "ONLINE" : "OFFLINE", (unsigned long)m.ok_count, (unsigned long)m.timeout_count,
                         (unsigned long)m.bad_count);
        }
        mbm_om_t om;
        if (mbm_om_get(&om))
            ESP_LOGI(TAG, "OM %s | TX1 %s TX2 %s | ok %lu, khong tra loi %lu, sai khung %lu", om.online ? "ONLINE" : "OFFLINE",
                     om.st.tx1_on ? "ON" : "OFF", om.st.tx2_on ? "ON" : "OFF", (unsigned long)om.ok_count,
                     (unsigned long)om.timeout_count, (unsigned long)om.bad_count);
        cloud_status_t cs;
        cloud_manager_get_status(&cs);
        ESP_LOGI(TAG, "MQTT %s | da gui %lu goi, ket noi %lu lan, bo %lu lan (mat ket noi)",
                 cs.connected ? "DA KET NOI" : "CHUA KET NOI", (unsigned long)cs.published, (unsigned long)cs.connects,
                 (unsigned long)cs.dropped);
    }
}

void app_main(void)
{
    init_nvs();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    device_id_init();

    init_time();
    init_peripherals();
    init_cloud(); /* truoc mach do va 4G: nhan duoc ngay su kien thay doi / co mang */
    init_measure_boards();

    const esp_partition_t *run = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "===== Gateway Noi Bai FW %s HW %s, id %s, phan vung %s, reset reason %d =====", APP_FW_VERSION,
             APP_HW_VERSION, device_id_get(), run ? run->label : "?", (int)esp_reset_reason());

    esp_event_handler_register(NETMGR_EVENT, ESP_EVENT_ANY_ID, on_net_event, NULL);

    const net_gsm_config_t gcfg = {
        .uart_num = SIM_UART_NUM,
        .tx_gpio = SIM_TX_GPIO,
        .rx_gpio = SIM_RX_GPIO,
        .reset_gpio = SIM_RESET_GPIO,
        .pwrkey_gpio = SIM_PWRKEY_GPIO,
        .apn = SIM_APN,
    };
    ESP_ERROR_CHECK(net_manager_init(&gcfg));

    const net_update_fw_config_t ucfg = {
        .ssid_prefix = UPDATE_FW_AP_SSID_PREFIX,
        .ap_password = UPDATE_FW_AP_PASSWORD,
        .admin_password = UPDATE_FW_ADMIN_PASSWORD,
        .channel = UPDATE_FW_AP_CHANNEL,
        .fw_version = APP_FW_VERSION,
        .hw_version = APP_HW_VERSION,
        .auto_off_min = UPDATE_FW_AP_AUTO_OFF_MIN,
        .status_cb = web_status,
    };
    if (net_update_fw_start(&ucfg) != ESP_OK)
        ESP_LOGE(TAG, "khong bat duoc AP nap firmware");

    static esp_timer_handle_t t;
    const esp_timer_create_args_t ta = {.callback = ota_confirm_cb, .name = "ota_ok"};
    if (esp_timer_create(&ta, &t) == ESP_OK)
        esp_timer_start_once(t, OTA_CONFIRM_AFTER_S * 1000000ULL);

    xTaskCreatePinnedToCore(stats_task, "stats", 3072, NULL, 1, NULL, 1);

    /* Giam sat thoi gian thuc: khong luu / gui bu goi cu. Mat mang -> bo goi trong luc do,
     * co mang lai cloud_manager gui trang thai moi nhat (retain). */
}