#include "net_gsm.h"
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "esp_netif.h"
#include "esp_netif_ppp.h"
#include "esp_modem_api.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "esp_event.h"

static const char *TAG = "net_gsm";

#define CONNECT_BIT BIT0
#define STOP_CMD_BIT BIT1
#define STOPPED_BIT BIT2
#define RESTART_BIT BIT3

#define SYNC_TRIES 20           /* x 500 ms: cho module tra loi AT sau reset */
#define SIGNAL_TRIES 60         /* x 1 s: cho bat song / dang ky mang */
#define PPP_CONNECT_TIMEOUT_MS 30000

/* Gian cach giua cac lan thu khi that bai lien tiep */
static const int s_backoff_ms[] = {5000, 10000, 30000, 60000, 120000};
#define BACKOFF_COUNT (sizeof(s_backoff_ms) / sizeof(s_backoff_ms[0]))

static EventGroupHandle_t s_events = NULL;
static SemaphoreHandle_t s_lock = NULL;
static bool s_started = false;
static int s_fail_count = 0;

static net_gsm_config_t s_cfg;
static char s_apn[64];
static esp_modem_dce_t *s_dce = NULL;
static esp_netif_t *s_ppp_netif = NULL;
static net_gsm_state_cb_t s_state_cb = NULL;
static net_gsm_status_t s_status = {.rssi = 99};

/* ================= Event handlers ================= */

static void on_ppp_status(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == NETIF_PPP_ERRORUSER)
        ESP_LOGW(TAG, "PPP: user interrupted");
    else if (id > NETIF_PPP_ERRORNONE && id < NETIF_PP_PHASE_OFFSET)
        ESP_LOGW(TAG, "PPP loi %" PRIi32, id);
}

static void on_ip_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == IP_EVENT_PPP_GOT_IP)
    {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        if (ev->esp_netif != s_ppp_netif)
            return;
        s_status.connected = true;
        s_status.ip = ev->ip_info.ip;
        s_status.sessions++;
        ESP_LOGI(TAG, "4G da ket noi, IP " IPSTR, IP2STR(&ev->ip_info.ip));
        if (s_state_cb)
            s_state_cb(true, s_ppp_netif);
        xEventGroupSetBits(s_events, CONNECT_BIT);
    }
    else if (id == IP_EVENT_PPP_LOST_IP)
    {
        ESP_LOGW(TAG, "4G mat IP -> khoi dong lai module");
        xEventGroupSetBits(s_events, RESTART_BIT);
    }
}

/* ================= vong doi 1 phien PPP ================= */

static void modem_hw_reset(void)
{
    if (s_cfg.pwrkey_gpio >= 0)
    {
        gpio_set_level(s_cfg.pwrkey_gpio, 0);
        vTaskDelay(pdMS_TO_TICKS(1000));
        gpio_set_level(s_cfg.pwrkey_gpio, 1);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (s_cfg.reset_gpio >= 0)
    {
        ESP_LOGI(TAG, "reset A7680C");
        gpio_set_level(s_cfg.reset_gpio, 1);
        vTaskDelay(pdMS_TO_TICKS(2500));
        gpio_set_level(s_cfg.reset_gpio, 0);
        vTaskDelay(pdMS_TO_TICKS(8000)); /* module khoi dong */
    }
}

static void set_disconnected(void)
{
    bool was = s_status.connected;
    s_status.connected = false;
    s_status.ip.addr = 0;
    if (was && s_state_cb)
        s_state_cb(false, s_ppp_netif);
}

static bool ppp_session_open(void)
{
    modem_hw_reset();

    esp_modem_dce_config_t dce_config = ESP_MODEM_DCE_DEFAULT_CONFIG(s_apn);
    esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_PPP();
    s_ppp_netif = esp_netif_new(&netif_cfg);
    if (!s_ppp_netif)
    {
        ESP_LOGE(TAG, "esp_netif_new(PPP) loi");
        return false;
    }

    esp_modem_dte_config_t dte_config = ESP_MODEM_DTE_DEFAULT_CONFIG();
    dte_config.uart_config.port_num = s_cfg.uart_num;
    dte_config.uart_config.tx_io_num = s_cfg.tx_gpio;
    dte_config.uart_config.rx_io_num = s_cfg.rx_gpio;
    dte_config.uart_config.rts_io_num = -1;
    dte_config.uart_config.cts_io_num = -1;
    dte_config.uart_config.flow_control = ESP_MODEM_FLOW_CONTROL_NONE;
    dte_config.uart_config.rx_buffer_size = 4096;
    dte_config.uart_config.tx_buffer_size = 2048;
    dte_config.uart_config.event_queue_size = 30;
    dte_config.task_stack_size = 4096;
    dte_config.task_priority = 5;
    dte_config.dte_buffer_size = 1024;

    s_dce = esp_modem_new(&dte_config, &dce_config, s_ppp_netif);
    if (!s_dce)
    {
        ESP_LOGE(TAG, "esp_modem_new loi");
        return false;
    }

    /* 1. Module tra loi AT */
    bool synced = false;
    for (int i = 0; i < SYNC_TRIES && !synced; i++)
    {
        synced = esp_modem_sync(s_dce) == ESP_OK;
        if (!synced)
            vTaskDelay(pdMS_TO_TICKS(500));
    }
    if (!synced)
    {
        ESP_LOGE(TAG, "A7680C khong tra loi AT (kiem tra nguon / day UART TX-RX)");
        return false;
    }

    /* 2. Thong tin module (khong bat buoc) */
    char buf[64] = {0};
    if (esp_modem_get_imei(s_dce, buf) == ESP_OK)
        strlcpy(s_status.imei, buf, sizeof(s_status.imei));
    char resp[128] = {0};
    if (esp_modem_at(s_dce, "AT+CICCID", resp, 1000) == ESP_OK)
    {
        const char *p = strstr(resp, "+ICCID:");
        p = p ? p + 7 : resp;
        while (*p == ' ')
            p++;
        strlcpy(s_status.iccid, p, sizeof(s_status.iccid));
        char *e = strpbrk(s_status.iccid, "\r\n");
        if (e)
            *e = 0;
    }
    else
    {
        ESP_LOGW(TAG, "khong doc duoc ICCID (chua cam SIM?)");
    }

    /* 3. Cho song + dang ky mang */
    int rssi = 99, ber = 0;
    bool signal_ok = false;
    for (int i = 0; i < SIGNAL_TRIES; i++)
    {
        if (esp_modem_get_signal_quality(s_dce, &rssi, &ber) == ESP_OK && rssi > 0 && rssi < 99)
        {
            int attached = 0;
            if (esp_modem_get_network_attachment_state(s_dce, &attached) == ESP_OK && attached)
            {
                signal_ok = true;
                break;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    s_status.rssi = rssi;
    if (!signal_ok)
    {
        ESP_LOGE(TAG, "khong bat duoc song / chua dang ky mang sau %d giay (rssi=%d)", SIGNAL_TRIES, rssi);
        return false;
    }
    int act = 0;
    memset(buf, 0, sizeof(buf));
    if (esp_modem_get_operator_name(s_dce, buf, &act) == ESP_OK)
        strlcpy(s_status.operator_name, buf, sizeof(s_status.operator_name));
    ESP_LOGI(TAG, "song OK: rssi=%d (%d dBm) nha mang=%s IMEI=%s", rssi, -113 + 2 * rssi, s_status.operator_name,
             s_status.imei);

    /* 4. Vao che do du lieu -> PPP */
    xEventGroupClearBits(s_events, CONNECT_BIT);
    esp_err_t err = esp_modem_set_mode(s_dce, ESP_MODEM_MODE_DATA);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "vao DATA mode loi: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

static void ppp_session_close(void)
{
    set_disconnected();
    if (s_dce)
    {
        esp_modem_destroy(s_dce);
        s_dce = NULL;
    }
    if (s_ppp_netif)
    {
        esp_netif_destroy(s_ppp_netif);
        s_ppp_netif = NULL;
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
}

/* Cho truoc lan thu sau. true = co lenh dung */
static bool wait_backoff(void)
{
    int idx = s_fail_count < (int)BACKOFF_COUNT ? s_fail_count : (int)BACKOFF_COUNT - 1;
    int ms = s_backoff_ms[idx];
    s_fail_count++;
    s_status.failures++;
    ESP_LOGW(TAG, "thu lai 4G sau %d giay (lan loi thu %d)", ms / 1000, s_fail_count);
    EventBits_t b = xEventGroupWaitBits(s_events, STOP_CMD_BIT, pdTRUE, pdFALSE, pdMS_TO_TICKS(ms));
    return (b & STOP_CMD_BIT) != 0;
}

static void gsm_task(void *arg)
{
    for (;;)
    {
        xEventGroupClearBits(s_events, RESTART_BIT);
        if (!ppp_session_open())
        {
            ppp_session_close();
            if (wait_backoff())
                break;
            continue;
        }

        EventBits_t b = xEventGroupWaitBits(s_events, CONNECT_BIT | STOP_CMD_BIT, pdFALSE, pdFALSE,
                                            pdMS_TO_TICKS(PPP_CONNECT_TIMEOUT_MS));
        if (b & STOP_CMD_BIT)
        {
            ppp_session_close();
            break;
        }
        if (!(b & CONNECT_BIT))
        {
            ESP_LOGW(TAG, "PPP khong len sau %d giay (sai APN? het tien?)", PPP_CONNECT_TIMEOUT_MS / 1000);
            ppp_session_close();
            if (wait_backoff())
                break;
            continue;
        }

        s_fail_count = 0;
        b = xEventGroupWaitBits(s_events, STOP_CMD_BIT | RESTART_BIT, pdFALSE, pdFALSE, portMAX_DELAY);
        ppp_session_close();
        if (b & STOP_CMD_BIT)
            break;
        ESP_LOGW(TAG, "khoi dong lai phien 4G");
    }
    xEventGroupClearBits(s_events, STOP_CMD_BIT);
    xEventGroupSetBits(s_events, STOPPED_BIT);
    vTaskDelete(NULL);
}

/* ================= API ================= */

esp_err_t net_gsm_init(const net_gsm_config_t *cfg)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    s_cfg = *cfg;
    strlcpy(s_apn, cfg->apn ? cfg->apn : "", sizeof(s_apn));
    s_cfg.apn = s_apn;

    uint64_t mask = 0;
    if (s_cfg.reset_gpio >= 0)
        mask |= 1ULL << s_cfg.reset_gpio;
    if (s_cfg.pwrkey_gpio >= 0)
        mask |= 1ULL << s_cfg.pwrkey_gpio;
    if (mask)
    {
        gpio_config_t io = {
            .pin_bit_mask = mask,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&io);
        if (s_cfg.reset_gpio >= 0)
            gpio_set_level(s_cfg.reset_gpio, 0); /* khong giu reset */
        if (s_cfg.pwrkey_gpio >= 0)
            gpio_set_level(s_cfg.pwrkey_gpio, 1);
    }

    s_events = xEventGroupCreate();
    s_lock = xSemaphoreCreateMutex();
    esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &on_ip_event, NULL);
    esp_event_handler_register(NETIF_PPP_STATUS, ESP_EVENT_ANY_ID, &on_ppp_status, NULL);

    ESP_LOGI(TAG, "init: uart=%d tx=%d rx=%d reset=%d apn=%s", s_cfg.uart_num, s_cfg.tx_gpio, s_cfg.rx_gpio,
             s_cfg.reset_gpio, s_apn);
    return ESP_OK;
}

void net_gsm_set_state_cb(net_gsm_state_cb_t cb)
{
    s_state_cb = cb;
}

void net_gsm_start(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_started)
    {
        xEventGroupClearBits(s_events, STOP_CMD_BIT | STOPPED_BIT | RESTART_BIT);
        s_fail_count = 0;
        if (xTaskCreatePinnedToCore(gsm_task, "net_gsm", 6144, NULL, 5, NULL, 0) == pdPASS)
            s_started = true;
    }
    xSemaphoreGive(s_lock);
}

void net_gsm_stop(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_started)
    {
        xEventGroupSetBits(s_events, STOP_CMD_BIT);
        xEventGroupWaitBits(s_events, STOPPED_BIT, pdTRUE, pdTRUE, portMAX_DELAY);
        s_started = false;
    }
    xSemaphoreGive(s_lock);
}

void net_gsm_restart(void)
{
    if (s_events)
        xEventGroupSetBits(s_events, RESTART_BIT);
}

esp_netif_t *net_gsm_get_netif(void)
{
    return s_status.connected ? s_ppp_netif : NULL;
}

void net_gsm_get_status(net_gsm_status_t *out)
{
    if (out)
        *out = s_status;
}
