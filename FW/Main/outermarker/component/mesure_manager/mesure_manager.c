#include "mesure_manager.h"

#include <string.h>
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "mesure";

#define AVG_SAMPLES 4
#define TASK_STACK 3072
#define TASK_PRIO 5

typedef struct
{
    mesure_channel_config_t cfg;
    adc_channel_t chan;
    adc_cali_handle_t cali;
    mesure_channel_t st;
    bool cand;             /* trang thai dang cho debounce */
    int64_t cand_since_us;
    int64_t last_on_us;
    uint32_t err_count;
    /* min / max theo cua so 1 s (giu cua so truoc + cua so hien tai) */
    uint16_t win_min, win_max, prev_min, prev_max;
    int64_t win_start_us;
} chan_t;

static uint32_t s_period_ms;
static adc_oneshot_unit_handle_t s_adc;
static chan_t s_ch[MM_CH_COUNT];
static SemaphoreHandle_t s_mtx;
static mesure_change_cb_t s_cb;
static void *s_cb_ctx;

static adc_cali_handle_t make_cali(adc_channel_t ch)
{
    adc_cali_handle_t h = NULL;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t c = {
        .unit_id = ADC_UNIT_1, .chan = ch, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    if (adc_cali_create_scheme_curve_fitting(&c, &h) != ESP_OK)
        h = NULL;
#endif
    return h;
}

static bool read_mv(chan_t *c, uint16_t *mv)
{
    int sum = 0;
    for (int i = 0; i < AVG_SAMPLES; i++)
    {
        int raw;
        if (adc_oneshot_read(s_adc, c->chan, &raw) != ESP_OK)
            return false;
        sum += raw;
    }
    int raw = sum / AVG_SAMPLES;
    int v;
    if (c->cali && adc_cali_raw_to_voltage(c->cali, raw, &v) == ESP_OK)
        *mv = (uint16_t)v;
    else
        *mv = (uint16_t)(raw * 3100 / 4095); /* khong co hieu chinh: uoc luong */
    return true;
}

/* Cap nhat 1 kenh voi mau moi. Tra true neu "on" thay doi */
static bool update_channel(chan_t *c, bool ok, uint16_t mv, int64_t now)
{
    mesure_channel_t *st = &c->st;
    const mesure_channel_config_t *k = &c->cfg;

    if (!ok)
    {
        if (++c->err_count >= 10 && st->ok)
        {
            st->ok = false;
            ESP_LOGE(TAG, "%s: doc ADC loi", k->name);
        }
    }
    else
    {
        c->err_count = 0;
        st->ok = true;
        st->mv = mv;

        if (now - c->win_start_us >= 1000000)
        {
            c->prev_min = c->win_min;
            c->prev_max = c->win_max;
            c->win_min = c->win_max = mv;
            c->win_start_us = now;
        }
        if (mv < c->win_min)
            c->win_min = mv;
        if (mv > c->win_max)
            c->win_max = mv;
        st->min_mv = c->prev_max ? (c->win_min < c->prev_min ? c->win_min : c->prev_min) : c->win_min;
        st->max_mv = c->win_max > c->prev_max ? c->win_max : c->prev_max;

        /* nguong co tre -> trang thai mong muon */
        bool want = c->cand;
        const bool to_on = k->active_low ? (mv <= k->on_mv) : (mv >= k->on_mv);
        const bool to_off = k->active_low ? (mv >= k->off_mv) : (mv <= k->off_mv);
        if (to_on)
            want = true;
        else if (to_off)
            want = false;

        /* debounce */
        if (want != c->cand)
        {
            c->cand = want;
            c->cand_since_us = now;
        }
        if (c->cand != st->raw_on && now - c->cand_since_us >= (int64_t)k->debounce_ms * 1000)
        {
            st->raw_on = c->cand;
            if (st->raw_on)
                st->on_count++;
        }
        if (st->raw_on)
            c->last_on_us = now;
    }

    const int64_t hold_us = (int64_t)k->hold_ms * 1000;
    bool on = st->ok && (st->raw_on || (hold_us && c->last_on_us && now - c->last_on_us < hold_us));
    if (on == st->on)
        return false;
    st->on = on;
    return true;
}

static void mesure_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    for (;;)
    {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(s_period_ms));
        const int64_t now = esp_timer_get_time();

        for (int i = 0; i < MM_CH_COUNT; i++)
        {
            chan_t *c = &s_ch[i];
            uint16_t mv = 0;
            bool ok = read_mv(c, &mv);

            xSemaphoreTake(s_mtx, portMAX_DELAY);
            bool changed = update_channel(c, ok, mv, now);
            mesure_channel_t copy = c->st;
            xSemaphoreGive(s_mtx);

            if (changed)
            {
                ESP_LOGI(TAG, "%s: %s (%u mV)", c->cfg.name, copy.on ? "ON" : "OFF", copy.mv);
                if (s_cb)
                    s_cb(i, &copy, s_cb_ctx);
            }
        }
    }
}

esp_err_t mesure_manager_init(const mesure_manager_config_t *cfg)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    if (s_mtx)
        return ESP_ERR_INVALID_STATE;
    s_period_ms = cfg->sample_period_ms ? cfg->sample_period_ms : 10;

    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1};
    esp_err_t err = adc_oneshot_new_unit(&ucfg, &s_adc);
    if (err != ESP_OK)
        return err;

    adc_oneshot_chan_cfg_t ccfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    for (int i = 0; i < MM_CH_COUNT; i++)
    {
        chan_t *c = &s_ch[i];
        c->cfg = cfg->ch[i];
        if (!c->cfg.name)
            c->cfg.name = "?";
        /* nguong phai co khoang tre dung chieu, neu dat nguoc thi tu sua */
        if (c->cfg.active_low && c->cfg.off_mv <= c->cfg.on_mv)
            c->cfg.off_mv = c->cfg.on_mv + c->cfg.on_mv / 2;
        if (!c->cfg.active_low && c->cfg.off_mv >= c->cfg.on_mv)
            c->cfg.off_mv = c->cfg.on_mv * 2 / 3;

        adc_unit_t unit;
        err = adc_oneshot_io_to_channel(c->cfg.gpio, &unit, &c->chan);
        if (err != ESP_OK || unit != ADC_UNIT_1)
        {
            ESP_LOGE(TAG, "%s: GPIO%d khong phai chan ADC1", c->cfg.name, c->cfg.gpio);
            return ESP_ERR_INVALID_ARG;
        }
        if ((err = adc_oneshot_config_channel(s_adc, c->chan, &ccfg)) != ESP_OK)
            return err;
        c->cali = make_cali(c->chan);
        ESP_LOGI(TAG, "%s: GPIO%d = ADC1_CH%d, ON %s %u mV, OFF %s %u mV, debounce %lu ms, giu %lu ms%s",
                 c->cfg.name, c->cfg.gpio, c->chan, c->cfg.active_low ? "<=" : ">=", c->cfg.on_mv,
                 c->cfg.active_low ? ">=" : "<=", c->cfg.off_mv, (unsigned long)c->cfg.debounce_ms,
                 (unsigned long)c->cfg.hold_ms, c->cali ? "" : " (ADC khong hieu chinh)");
    }

    s_mtx = xSemaphoreCreateMutex();
    if (xTaskCreatePinnedToCore(mesure_task, "mesure", TASK_STACK, NULL, TASK_PRIO, NULL, 1) != pdPASS)
        return ESP_ERR_NO_MEM;
    return ESP_OK;
}

void mesure_manager_set_cb(mesure_change_cb_t cb, void *ctx)
{
    s_cb_ctx = ctx;
    s_cb = cb;
}

bool mesure_manager_get(int ch, mesure_channel_t *out)
{
    if (!s_mtx || ch < 0 || ch >= MM_CH_COUNT || !out)
        return false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_ch[ch].st;
    xSemaphoreGive(s_mtx);
    return true;
}

bool mesure_manager_get_config(int ch, mesure_channel_config_t *out)
{
    if (ch < 0 || ch >= MM_CH_COUNT || !out)
        return false;
    if (s_mtx)
        xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_ch[ch].cfg;
    if (s_mtx)
        xSemaphoreGive(s_mtx);
    return true;
}

#define THRESH_MAX_MV 3300
#define THRESH_MIN_GAP_MV 20 /* khoang tre toi thieu giua 2 nguong */

bool mesure_manager_threshold_valid(uint16_t on_mv, uint16_t off_mv, bool on_high, const char **msg)
{
    const char *m = NULL;
    if (on_mv > THRESH_MAX_MV || off_mv > THRESH_MAX_MV)
        m = "Ngưỡng phải trong 0..3300 mV.";
    else if (on_high && on_mv < off_mv + THRESH_MIN_GAP_MV)
        m = "\"Cao hơn là ON\": ngưỡng ON phải lớn hơn ngưỡng OFF ít nhất 20 mV.";
    else if (!on_high && off_mv < on_mv + THRESH_MIN_GAP_MV)
        m = "\"Cao hơn là OFF\": ngưỡng OFF phải lớn hơn ngưỡng ON ít nhất 20 mV.";
    if (msg)
        *msg = m;
    return m == NULL;
}

esp_err_t mesure_manager_set_threshold(int ch, uint16_t on_mv, uint16_t off_mv, bool on_high)
{
    if (ch < 0 || ch >= MM_CH_COUNT || !s_mtx || !mesure_manager_threshold_valid(on_mv, off_mv, on_high, NULL))
        return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    chan_t *c = &s_ch[ch];
    c->cfg.on_mv = on_mv;
    c->cfg.off_mv = off_mv;
    c->cfg.active_low = !on_high;
    xSemaphoreGive(s_mtx);
    ESP_LOGI(TAG, "%s: nguong moi ON %s %u mV, OFF %s %u mV", c->cfg.name, on_high ? ">=" : "<=", on_mv,
             on_high ? "<=" : ">=", off_mv);
    return ESP_OK;
}

const char *mesure_manager_name(int ch)
{
    return (ch >= 0 && ch < MM_CH_COUNT) ? s_ch[ch].cfg.name : "?";
}