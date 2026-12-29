#include "mesure_board_manager.h"
#include "uart_bus.h"

#include <string.h>
#include <time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "mbm";

#define RX_BUF_LEN 64
#define SA500_PREAMBLE_LEN 3
#define READ_SLICE_MS 15  /* doc tung lat ngan de tra ve ngay khi du khung */
#define GAP_MS 20         /* nghi giua 2 lan hoi tren bus */
#define TASK_STACK 4096
#define TASK_PRIO 6

static mbm_config_t s_cfg;
static SemaphoreHandle_t s_mtx;
static mbm_sa500_main_t s_sa500[MBM_SA500_MAIN_COUNT];
static mbm_sa500_cb_t s_cb;
static void *s_cb_ctx;
static bool s_crc_reported;

static mbm_om_t s_om;
static mbm_om_cb_t s_om_cb;
static void *s_om_cb_ctx;
static uint8_t s_om_seq;

static const uint8_t SA500_ADDRS[MBM_SA500_MAIN_COUNT] = {SA500_ADDR_MAIN1, SA500_ADDR_MAIN2};

static void hex_str(const uint8_t *p, size_t n, char *out, size_t cap)
{
    size_t k = 0;
    for (size_t i = 0; i < n && k + 3 < cap; i++)
        k += snprintf(out + k, cap - k, "%02X ", p[i]);
    if (k)
        out[k - 1] = 0;
    else
        out[0] = 0;
}

static void emit(mbm_sa500_event_t ev, int idx)
{
    if (!s_cb)
        return;
    mbm_sa500_main_t copy;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    copy = s_sa500[idx];
    xSemaphoreGive(s_mtx);
    s_cb(ev, idx, &copy, s_cb_ctx);
}

/* Gui lenh hoi va cho khung tra loi. Tra SA500_OK + st, hoac loi. *got = so byte nhan duoc */
static sa500_result_t sa500_query(uint8_t addr, sa500_status_t *st, uint8_t *rx, size_t *got)
{
    /* 3 byte 0x00 dau lenh: bo nhan cua Main bat dau gom khung o bat ky byte 0x66 nao va gom du 4 byte,
     * goi cua mach khac tren bus (Outer Marker) co the chua 0x66 -> Main dang gom do. 3 byte 0 lap day
     * khung do (Main bo qua) truoc khi lenh that toi; neu Main dang roi thi byte 0 bi bo qua. */
    uint8_t req[SA500_PREAMBLE_LEN + SA500_REQ_LEN] = {0};
    sa500_build_request(addr, req + SA500_PREAMBLE_LEN);

    uart_bus_flush_rx(s_cfg.uart_num);
    if (uart_bus_write(s_cfg.uart_num, req, sizeof(req), 100) != ESP_OK)
    {
        *got = 0;
        return SA500_ERR_LEN;
    }

    size_t len = 0;
    sa500_result_t r = SA500_ERR_LEN;
    const int64_t deadline = esp_timer_get_time() + (int64_t)s_cfg.sa500_resp_timeout_ms * 1000;
    while (len < RX_BUF_LEN)
    {
        int n = uart_bus_read(s_cfg.uart_num, rx + len, RX_BUF_LEN - len, READ_SLICE_MS);
        if (n > 0)
        {
            len += n;
            r = sa500_find_response(rx, len, addr, s_cfg.sa500_crc, st);
            if (r == SA500_OK)
                break;
        }
        if (esp_timer_get_time() >= deadline)
            break;
    }
    *got = len;
    if (len == 0)
        return SA500_ERR_LEN;
    return r;
}

static void sa500_poll_one(int idx)
{
    const uint8_t addr = SA500_ADDRS[idx];
    uint8_t rx[RX_BUF_LEN];
    size_t got = 0;
    sa500_status_t st;

    sa500_result_t r = sa500_query(addr, &st, rx, &got);

    bool went_online = false, went_offline = false, changed = false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    mbm_sa500_main_t *m = &s_sa500[idx];
    if (r == SA500_OK)
    {
        /* Khung khac khung truoc (bat ky byte du lieu nao, bo 2 byte CRC) -> day len server ngay */
        changed = !m->has_data || memcmp(m->st.raw, st.raw, SA500_RESP_LEN - 2) != 0;
        m->st = st;
        m->has_data = true;
        m->last_ok_us = esp_timer_get_time();
        time_t now = time(NULL);
        m->last_ok_time = now > 1700000000 ? now : 0;
        m->miss_count = 0;
        m->ok_count++;
        m->last_error = SA500_OK;
        if (!m->online)
        {
            m->online = true;
            went_online = true;
        }
    }
    else
    {
        if (got == 0)
            m->timeout_count++;
        else
            m->bad_count++;
        m->last_error = r;
        if (m->miss_count < 255)
            m->miss_count++;
        if (m->online && m->miss_count >= s_cfg.sa500_offline_after)
        {
            m->online = false;
            went_offline = true;
        }
    }
    const uint32_t miss = m->miss_count;
    xSemaphoreGive(s_mtx);

    char hex[RX_BUF_LEN * 3 + 1];
    if (r == SA500_OK)
    {
        if (!s_crc_reported)
        {
            /* Chua biet thuat toan CRC: thu cac kieu thong dung, in ra kieu nao khop voi C1 C2 */
            s_crc_reported = true;
            uint32_t mask = sa500_crc_detect(st.raw);
            if (!mask)
                ESP_LOGW(TAG, "SA500 CRC %02X %02X: khong khop kieu CRC nao da biet", st.raw[14], st.raw[15]);
            for (int k = SA500_CRC_MODBUS_LO_HI; k <= SA500_CRC_SUM16_HI_LO; k++)
                if (mask & (1u << k))
                    ESP_LOGW(TAG, "SA500 CRC khop: %s -> dat SA500_CRC_MODE = %d trong app_config.h", sa500_crc_name(k), k);
        }
        if (changed)
        {
            hex_str(st.raw, SA500_RESP_LEN, hex, sizeof(hex));
            ESP_LOGI(TAG, "SA500 Main%d: %s | RF %u PA %u LV %u MOD %u", idx + 1, hex, st.rf_meter, st.pa_meter,
                     st.rf_level, st.mod);
        }
    }
    else
    {
        hex_str(rx, got, hex, sizeof(hex));
        if (miss <= s_cfg.sa500_offline_after) /* tranh lap log khi Main tat han */
            ESP_LOGW(TAG, "SA500 Main%d (0x%02X): %s, nhan %u byte [%s]", idx + 1, addr,
                     got ? sa500_result_str(r) : "khong tra loi (kiem tra day A/B, nguon, dia chi Main: giu Set+Low = A1 / Set+High = A2 trong 5 s)",
                     (unsigned)got, hex);
    }

    if (went_online)
    {
        ESP_LOGI(TAG, "SA500 Main%d: KET NOI", idx + 1);
        emit(MBM_SA500_EVT_ONLINE, idx);
    }
    if (went_offline)
    {
        ESP_LOGE(TAG, "SA500 Main%d: MAT KET NOI", idx + 1);
        emit(MBM_SA500_EVT_OFFLINE, idx);
    }
    if (r == SA500_OK)
    {
        if (changed)
            emit(MBM_SA500_EVT_DATA_CHANGED, idx);
        emit(MBM_SA500_EVT_POLLED, idx);
    }
}

/* ================= Outer Marker ================= */

static void om_emit(mbm_om_event_t ev)
{
    if (!s_om_cb)
        return;
    mbm_om_t copy;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    copy = s_om;
    xSemaphoreGive(s_mtx);
    s_om_cb(ev, &copy, s_om_cb_ctx);
}

static void om_poll(void)
{
    uint8_t req[OMP_REQ_LEN];
    uint8_t rx[RX_BUF_LEN];
    size_t len = 0;
    omp_status_t st;
    omp_result_t r = OMP_NEED_MORE;

    s_om_seq = omp_next_seq(s_om_seq);
    omp_build_request(OMP_CMD_STATUS, s_om_seq, req);
    uart_bus_flush_rx(s_cfg.uart_num);
    if (uart_bus_write(s_cfg.uart_num, req, sizeof(req), 100) == ESP_OK)
    {
        const int64_t deadline = esp_timer_get_time() + (int64_t)s_cfg.om_resp_timeout_ms * 1000;
        while (len < RX_BUF_LEN)
        {
            int n = uart_bus_read(s_cfg.uart_num, rx + len, RX_BUF_LEN - len, READ_SLICE_MS);
            if (n > 0)
            {
                len += n;
                r = omp_find_response(rx, len, OMP_CMD_STATUS, s_om_seq, &st);
                if (r == OMP_OK || r == OMP_ERR_NACK)
                    break;
            }
            if (esp_timer_get_time() >= deadline)
                break;
        }
    }

    bool went_online = false, went_offline = false, changed = false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    if (r == OMP_OK)
    {
        /* Khung khac khung truoc (bat ky truong nao) -> day len server ngay */
        changed = !s_om.has_data || memcmp(&s_om.st, &st, sizeof(st)) != 0;
        s_om.st = st;
        s_om.has_data = true;
        s_om.last_ok_us = esp_timer_get_time();
        s_om.miss_count = 0;
        s_om.ok_count++;
        s_om.last_error = OMP_OK;
        if (!s_om.online)
            s_om.online = went_online = true;
    }
    else
    {
        if (len == 0)
            s_om.timeout_count++;
        else
            s_om.bad_count++;
        s_om.last_error = r;
        if (s_om.miss_count < 255)
            s_om.miss_count++;
        if (s_om.online && s_om.miss_count >= s_cfg.om_offline_after)
        {
            s_om.online = false;
            went_offline = true;
        }
    }
    const uint32_t miss = s_om.miss_count;
    xSemaphoreGive(s_mtx);

    if (r == OMP_OK)
    {
        if (changed)
            ESP_LOGI(TAG, "OM: LED may phat I %s | II %s | СЕТЬ I %s | СЕТЬ II %s", st.tx1_on ? "ON" : "OFF",
                     st.tx2_on ? "ON" : "OFF", st.net1_on ? "ВКЛ" : "ОТКЛ", st.net2_on ? "ВКЛ" : "ОТКЛ");
    }
    else if (miss <= s_cfg.om_offline_after)
    {
        char hex[RX_BUF_LEN * 3 + 1];
        hex_str(rx, len, hex, sizeof(hex));
        ESP_LOGW(TAG, "OM (0x%02X): %s, nhan %u byte [%s]", OMP_ADDR_OM, len ? omp_result_str(r) : "khong tra loi",
                 (unsigned)len, hex);
    }

    if (went_online)
    {
        ESP_LOGI(TAG, "OM: KET NOI");
        om_emit(MBM_OM_EVT_ONLINE);
    }
    if (went_offline)
    {
        ESP_LOGE(TAG, "OM: MAT KET NOI");
        om_emit(MBM_OM_EVT_OFFLINE);
    }
    if (r == OMP_OK)
    {
        if (changed)
            om_emit(MBM_OM_EVT_DATA_CHANGED);
        om_emit(MBM_OM_EVT_POLLED);
    }
}

static void mbm_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    for (;;)
    {
        if (uart_bus_lock(s_cfg.uart_num, 1000))
        {
            for (int i = 0; i < MBM_SA500_MAIN_COUNT; i++)
            {
                sa500_poll_one(i);
                vTaskDelay(pdMS_TO_TICKS(GAP_MS));
            }
            if (s_cfg.om_enable)
            {
                om_poll();
                vTaskDelay(pdMS_TO_TICKS(GAP_MS));
            }
            uart_bus_unlock(s_cfg.uart_num);
        }
        vTaskDelayUntil(&last, pdMS_TO_TICKS(s_cfg.sa500_poll_period_ms));
        /* Neu chu ky bi vuot (Main khong tra loi) thi khong don lich */
        if ((int32_t)(xTaskGetTickCount() - last) > 0)
            last = xTaskGetTickCount();
    }
}

esp_err_t mbm_init(const mbm_config_t *cfg)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    if (s_mtx)
        return ESP_ERR_INVALID_STATE;

    s_cfg = *cfg;
    if (!s_cfg.sa500_poll_period_ms)
        s_cfg.sa500_poll_period_ms = 500;
    if (!s_cfg.sa500_resp_timeout_ms)
        s_cfg.sa500_resp_timeout_ms = 350;
    if (!s_cfg.sa500_offline_after)
        s_cfg.sa500_offline_after = 3;
    if (!s_cfg.baud)
        s_cfg.baud = 9600;
    if (!s_cfg.om_resp_timeout_ms)
        s_cfg.om_resp_timeout_ms = 150;
    if (!s_cfg.om_offline_after)
        s_cfg.om_offline_after = 3;

    const uart_bus_config_t ucfg = {
        .port = s_cfg.uart_num,
        .tx_gpio = s_cfg.tx_gpio,
        .rx_gpio = s_cfg.rx_gpio,
        .baud = s_cfg.baud,
        .parity = UART_PARITY_DISABLE,
        .stop = UART_STOP_BITS_1,
        .rx_buffer_size = 1024,
    };
    esp_err_t err = uart_bus_init(&ucfg);
    if (err != ESP_OK)
        return err;

    s_mtx = xSemaphoreCreateMutex();
    for (int i = 0; i < MBM_SA500_MAIN_COUNT; i++)
    {
        memset(&s_sa500[i], 0, sizeof(s_sa500[i]));
        s_sa500[i].addr = SA500_ADDRS[i];
    }

    if (xTaskCreatePinnedToCore(mbm_task, "rs485", TASK_STACK, NULL, TASK_PRIO, NULL, 1) != pdPASS)
        return ESP_ERR_NO_MEM;

    if (s_cfg.om_enable)
        ESP_LOGI(TAG, "Outer Marker: hoi 0x%02X, cho %lu ms", OMP_ADDR_OM, (unsigned long)s_cfg.om_resp_timeout_ms);
    ESP_LOGI(TAG, "SA500: hoi 0x%02X/0x%02X moi %lu ms, cho %lu ms, CRC %s", SA500_ADDR_MAIN1, SA500_ADDR_MAIN2,
             (unsigned long)s_cfg.sa500_poll_period_ms, (unsigned long)s_cfg.sa500_resp_timeout_ms,
             sa500_crc_name(s_cfg.sa500_crc));
    return ESP_OK;
}

void mbm_set_sa500_cb(mbm_sa500_cb_t cb, void *ctx)
{
    s_cb_ctx = ctx;
    s_cb = cb;
}

bool mbm_sa500_get(int idx, mbm_sa500_main_t *out)
{
    if (!s_mtx || idx < 0 || idx >= MBM_SA500_MAIN_COUNT || !out)
        return false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_sa500[idx];
    xSemaphoreGive(s_mtx);
    return true;
}

void mbm_set_om_cb(mbm_om_cb_t cb, void *ctx)
{
    s_om_cb_ctx = ctx;
    s_om_cb = cb;
}

bool mbm_om_get(mbm_om_t *out)
{
    if (!s_mtx || !out)
        return false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_om;
    xSemaphoreGive(s_mtx);
    return true;
}