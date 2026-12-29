/*
 * Mach do Outer Marker - Noi Bai
 *   - 2 cam bien quang LED may phat (Analog_1 / Analog_2), 2 cam bien Hall cong tac СЕТЬ I / II (Analog_3 / Analog_4)
 *   - Tra trang thai cho gateway qua RS485 (gw_manager, giao thuc gw_protocol.h)
 *   - WiFi AP nap firmware (net_manager -> net_update_fw)
 *   - LED: D12 AP dang phat, D10 ket noi gateway, D9 co LED may phat dang sang
 */
#include "app_config.h"

#include "nvs_flash.h"
#include "nvs.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "device_id.h"
#include "indicator.h"
#include "mesure_manager.h"
#include "gw_manager.h"
#include "net_manager.h"

static const char *TAG = "main";

/* Firmware moi chay on dinh chung nay giay -> xac nhan, khong quay ve ban cu */
#define OTA_CONFIRM_AFTER_S 60

enum
{
    LED_AP = 0,
    LED_GW,
    LED_SIGNAL,
    LED_COUNT
};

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

/* ================= LED ================= */

static void init_leds(void)
{
    const indicator_led_config_t leds[LED_COUNT] = {
        [LED_AP] = {"led_ap", LED_AP_GPIO, LED_ACTIVE_LEVEL, LED_AP_MIN_MS, LED_AP_MAX_MS},
        [LED_GW] = {"led_gw", LED_GW_GPIO, LED_ACTIVE_LEVEL, LED_GW_MIN_MS, LED_GW_MAX_MS},
        [LED_SIGNAL] = {"led_sig", LED_SIGNAL_GPIO, LED_ACTIVE_LEVEL, LED_SIGNAL_MIN_MS, LED_SIGNAL_MAX_MS},
    };
    if (indicator_init(leds, LED_COUNT) != ESP_OK)
        ESP_LOGE(TAG, "khoi tao LED loi");
}

/* D9: nhay khi co it nhat 1 LED may phat dang sang */
static void on_measure_change(int ch, const mesure_channel_t *st, void *ctx)
{
    if (ch != MM_CH_TX1 && ch != MM_CH_TX2)
        return; /* cong tac СЕТЬ khong lien quan D9 */
    mesure_channel_t c1 = {0}, c2 = {0};
    mesure_manager_get(MM_CH_TX1, &c1);
    mesure_manager_get(MM_CH_TX2, &c2);
    indicator_set_active(LED_SIGNAL, c1.on || c2.on);
}

static void on_gw_link(bool online)
{
    indicator_set_active(LED_GW, online);
}

static void on_ap_state(bool running)
{
    indicator_set_active(LED_AP, running);
}

/* ================= trang web nap FW: them trang thai do ================= */

static void add_channel(cJSON *o, const char *name, int ch)
{
    mesure_channel_t c = {0};
    mesure_manager_get(ch, &c);
    cJSON *t = cJSON_AddObjectToObject(o, name);
    cJSON_AddBoolToObject(t, "ok", c.ok);
    cJSON_AddBoolToObject(t, "on", c.on);
    cJSON_AddNumberToObject(t, "mv", c.mv);
    cJSON_AddNumberToObject(t, "blinks", c.on_count);
}

/* ================= nguong ADC: mac dinh (app_config.h) + ban sua tren web (NVS) ================= */

#define THR_NVS_NS "adc_thr"

typedef struct
{
    uint16_t on_mv;
    uint16_t off_mv;
    uint8_t on_high;
    uint8_t ver; /* = 1 */
} thr_t;

static const thr_t THR_DEFAULT[MM_CH_COUNT] = {
    [MM_CH_TX1] = {OM_A1_ON_MV, OM_A1_OFF_MV, OM_A1_ON_IS_HIGH, 1},
    [MM_CH_TX2] = {OM_A2_ON_MV, OM_A2_OFF_MV, OM_A2_ON_IS_HIGH, 1},
    [MM_CH_NET1] = {OM_A3_ON_MV, OM_A3_OFF_MV, OM_A3_ON_IS_HIGH, 1},
    [MM_CH_NET2] = {OM_A4_ON_MV, OM_A4_OFF_MV, OM_A4_ON_IS_HIGH, 1},
};

static bool s_thr_custom[MM_CH_COUNT]; /* kenh dang dung nguong sua tren web */

static void thr_key(int ch, char key[8])
{
    snprintf(key, 8, "ch%d", ch);
}

/* Doc nguong da luu (neu co va hop le) */
static bool thr_load(int ch, thr_t *out)
{
    nvs_handle_t h;
    if (nvs_open(THR_NVS_NS, NVS_READONLY, &h) != ESP_OK)
        return false;
    char key[8];
    thr_key(ch, key);
    size_t len = sizeof(*out);
    bool ok = nvs_get_blob(h, key, out, &len) == ESP_OK && len == sizeof(*out) && out->ver == 1 &&
              mesure_manager_threshold_valid(out->on_mv, out->off_mv, out->on_high, NULL);
    nvs_close(h);
    return ok;
}

static esp_err_t thr_save(int ch, const thr_t *t)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(THR_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;
    char key[8];
    thr_key(ch, key);
    err = t ? nvs_set_blob(h, key, t, sizeof(*t)) : nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        err = ESP_OK;
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    return err;
}

/* POST /api/config  {"ch":0..3,"on_mv":800,"off_mv":1200,"on_high":false}  hoac  {"ch":0..3,"reset":true} */
static bool web_config(const cJSON *req, char *msg, size_t msg_len)
{
    const cJSON *jch = cJSON_GetObjectItem(req, "ch");
    if (!cJSON_IsNumber(jch) || jch->valueint < 0 || jch->valueint >= MM_CH_COUNT)
    {
        snprintf(msg, msg_len, "Sai kênh.");
        return false;
    }
    const int ch = jch->valueint;
    const char *name = mesure_manager_name(ch);

    if (cJSON_IsTrue(cJSON_GetObjectItem(req, "reset")))
    {
        const thr_t *d = &THR_DEFAULT[ch];
        if (thr_save(ch, NULL) != ESP_OK || mesure_manager_set_threshold(ch, d->on_mv, d->off_mv, d->on_high) != ESP_OK)
        {
            snprintf(msg, msg_len, "Không đặt lại được.");
            return false;
        }
        s_thr_custom[ch] = false;
        snprintf(msg, msg_len, "Analog_%d: đã về ngưỡng mặc định trong firmware.", ch + 1);
        ESP_LOGW(TAG, "%s: ve nguong mac dinh", name);
        return true;
    }

    const cJSON *jon = cJSON_GetObjectItem(req, "on_mv"), *joff = cJSON_GetObjectItem(req, "off_mv");
    const cJSON *jhi = cJSON_GetObjectItem(req, "on_high");
    if (!cJSON_IsNumber(jon) || !cJSON_IsNumber(joff) || !cJSON_IsBool(jhi) || jon->valuedouble < 0 ||
        joff->valuedouble < 0)
    {
        snprintf(msg, msg_len, "Thiếu hoặc sai giá trị ngưỡng.");
        return false;
    }
    thr_t t = {(uint16_t)jon->valuedouble, (uint16_t)joff->valuedouble, cJSON_IsTrue(jhi), 1};
    const char *why = NULL;
    if (jon->valuedouble > 65535 || joff->valuedouble > 65535 ||
        !mesure_manager_threshold_valid(t.on_mv, t.off_mv, t.on_high, &why))
    {
        snprintf(msg, msg_len, "%s", why ? why : "Ngưỡng không hợp lệ.");
        return false;
    }
    if (thr_save(ch, &t) != ESP_OK)
    {
        snprintf(msg, msg_len, "Không lưu được vào bộ nhớ.");
        return false;
    }
    mesure_manager_set_threshold(ch, t.on_mv, t.off_mv, t.on_high);
    s_thr_custom[ch] = true;
    snprintf(msg, msg_len, "Analog_%d: đã lưu ON %s %u mV, OFF %s %u mV (giữ cả khi mất điện).", ch + 1,
             t.on_high ? "≥" : "≤", t.on_mv, t.on_high ? "≤" : "≥", t.off_mv);
    ESP_LOGW(TAG, "%s: luu nguong tu web", name);
    return true;
}

/* Debug 4 cong analog: dien ap, min/max ~1-2 s, nguong, trang thai */
static void add_adc_debug(cJSON *root)
{
    static const char *ports[MM_CH_COUNT] = {"Analog_1", "Analog_2", "Analog_3", "Analog_4"};
    cJSON *arr = cJSON_AddArrayToObject(root, "adc");
    for (int i = 0; i < MM_CH_COUNT; i++)
    {
        mesure_channel_t c = {0};
        mesure_channel_config_t k = {0};
        mesure_manager_get(i, &c);
        mesure_manager_get_config(i, &k);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "port", ports[i]);
        cJSON_AddStringToObject(o, "name", k.name ? k.name : "");
        cJSON_AddNumberToObject(o, "gpio", k.gpio);
        cJSON_AddBoolToObject(o, "ok", c.ok);
        cJSON_AddNumberToObject(o, "mv", c.mv);
        cJSON_AddNumberToObject(o, "min", c.min_mv);
        cJSON_AddNumberToObject(o, "max", c.max_mv);
        cJSON_AddNumberToObject(o, "on_mv", k.on_mv);
        cJSON_AddNumberToObject(o, "off_mv", k.off_mv);
        cJSON_AddBoolToObject(o, "on_high", !k.active_low);
        cJSON_AddBoolToObject(o, "raw", c.raw_on); /* trang thai tuc thoi (chua tinh giu 1,5 s cua LED) */
        cJSON_AddBoolToObject(o, "on", c.on);
        cJSON_AddBoolToObject(o, "custom", s_thr_custom[i]); /* dang dung nguong sua tren web */
        cJSON_AddNumberToObject(o, "def_on", THR_DEFAULT[i].on_mv);
        cJSON_AddNumberToObject(o, "def_off", THR_DEFAULT[i].off_mv);
        cJSON_AddBoolToObject(o, "def_high", THR_DEFAULT[i].on_high);
        cJSON_AddItemToArray(arr, o);
    }
}

static void web_status(cJSON *root)
{
    cJSON *o = cJSON_AddObjectToObject(root, "om");
    add_channel(o, "tx1", MM_CH_TX1);
    add_channel(o, "tx2", MM_CH_TX2);
    add_channel(o, "net1", MM_CH_NET1);
    add_channel(o, "net2", MM_CH_NET2);
    add_adc_debug(root);

    gw_link_status_t g;
    gw_manager_get_status(&g);
    cJSON *j = cJSON_AddObjectToObject(o, "gw");
    cJSON_AddBoolToObject(j, "online", g.online);
    cJSON_AddNumberToObject(j, "requests", g.requests);
    cJSON_AddNumberToObject(j, "nacks", g.nacks);
    cJSON_AddNumberToObject(j, "ago", g.last_rx_us ? (double)((esp_timer_get_time() - g.last_rx_us) / 1000000) : 0);
}

/* ================= OTA ================= */

static void ota_confirm_cb(void *arg)
{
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
        mesure_channel_t c[MM_CH_COUNT] = {0};
        for (int i = 0; i < MM_CH_COUNT; i++)
            mesure_manager_get(i, &c[i]);
        gw_link_status_t g;
        gw_manager_get_status(&g);
        ESP_LOGI(TAG, "TX1 %s %umV | TX2 %s %umV | СЕТЬ I %s %umV | СЕТЬ II %s %umV", c[0].on ? "ON" : "off",
                 c[0].mv, c[1].on ? "ON" : "off", c[1].mv, c[2].on ? "ВКЛ" : "ОТКЛ", c[2].mv,
                 c[3].on ? "ВКЛ" : "ОТКЛ", c[3].mv);
        ESP_LOGI(TAG, "GW %s, %lu lenh | heap %lu (min %lu)", g.online ? "ONLINE" : "OFFLINE", (unsigned long)g.requests,
                 (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size());
    }
}

/* Coi chua dung: ep IO15 ve 0 ngay khi khoi dong (phai dat chan la output thi set_level moi co tac dung) */
static void buzzer_off(void)
{
    gpio_reset_pin(BUZZER_GPIO);
    gpio_set_direction(BUZZER_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level(BUZZER_GPIO, 0);
}

void app_main(void)
{
    buzzer_off();
    init_nvs();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    device_id_init();
    init_leds();

    const esp_partition_t *run = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "===== Outer Marker FW %s HW %s, id %s, phan vung %s, reset reason %d =====", APP_FW_VERSION,
             APP_HW_VERSION, device_id_get(), run ? run->label : "?", (int)esp_reset_reason());
    mesure_manager_config_t mcfg = {
        .ch = {
            /* active_low = !ON_IS_HIGH: nguong cao hon la OFF <=> dien ap thap la ON */
            [MM_CH_TX1] = {"LED may phat I", OM_A1_GPIO, !OM_A1_ON_IS_HIGH, OM_A1_ON_MV, OM_A1_OFF_MV, 0, OM_LED_HOLD_MS},
            [MM_CH_TX2] = {"LED may phat II", OM_A2_GPIO, !OM_A2_ON_IS_HIGH, OM_A2_ON_MV, OM_A2_OFF_MV, 0, OM_LED_HOLD_MS},
            [MM_CH_NET1] = {"Cong tac СЕТЬ I", OM_A3_GPIO, !OM_A3_ON_IS_HIGH, OM_A3_ON_MV, OM_A3_OFF_MV, OM_SW_DEBOUNCE_MS, 0},
            [MM_CH_NET2] = {"Cong tac СЕТЬ II", OM_A4_GPIO, !OM_A4_ON_IS_HIGH, OM_A4_ON_MV, OM_A4_OFF_MV, OM_SW_DEBOUNCE_MS, 0},
        },
        .sample_period_ms = OM_SAMPLE_PERIOD_MS,
    };
    mesure_manager_set_cb(on_measure_change, NULL);
    /* Nguong da sua tren web (NVS) duoc uu tien hon mac dinh trong app_config.h */
    for (int i = 0; i < MM_CH_COUNT; i++)
    {
        thr_t t;
        if (thr_load(i, &t))
        {
            mcfg.ch[i].on_mv = t.on_mv;
            mcfg.ch[i].off_mv = t.off_mv;
            mcfg.ch[i].active_low = !t.on_high;
            s_thr_custom[i] = true;
            ESP_LOGW(TAG, "Analog_%d: dung nguong da luu tu web", i + 1);
        }
    }
    if (mesure_manager_init(&mcfg) != ESP_OK)
        ESP_LOGE(TAG, "khoi tao do ADC loi");

    const gw_manager_config_t gcfg = {
        .uart_num = RS485_UART_NUM,
        .tx_gpio = RS485_TX_GPIO,
        .rx_gpio = RS485_RX_GPIO,
        .baud = RS485_BAUD,
        .link_timeout_ms = GW_LINK_TIMEOUT_MS,
    };
    if (gw_manager_init(&gcfg, on_gw_link) != ESP_OK)
        ESP_LOGE(TAG, "khoi tao RS485 loi");

    const net_update_fw_config_t ucfg = {
        .ssid_prefix = UPDATE_FW_AP_SSID_PREFIX,
        .ap_password = UPDATE_FW_AP_PASSWORD,
        .admin_password = UPDATE_FW_ADMIN_PASSWORD,
        .channel = UPDATE_FW_AP_CHANNEL,
        .fw_version = APP_FW_VERSION,
        .hw_version = APP_HW_VERSION,
        .auto_off_min = UPDATE_FW_AP_AUTO_OFF_MIN,
        .status_cb = web_status,
        .ap_state_cb = on_ap_state,
        .config_cb = web_config,
    };
    net_manager_start(&ucfg);

    static esp_timer_handle_t t;
    const esp_timer_create_args_t ta = {.callback = ota_confirm_cb, .name = "ota_ok"};
    if (esp_timer_create(&ta, &t) == ESP_OK)
        esp_timer_start_once(t, OTA_CONFIRM_AFTER_S * 1000000ULL);

    xTaskCreatePinnedToCore(stats_task, "stats", 3072, NULL, 1, NULL, 1);
}