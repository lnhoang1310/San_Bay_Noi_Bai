#include "indicator.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"

static const char *TAG = "indicator";

#define BLINK_MIN_MS 50
#define BLINK_MAX_MS 300

typedef struct
{
    indicator_led_config_t cfg;
    esp_timer_handle_t timer;
    volatile bool active;
    bool on;
} led_t;

static led_t s_led[INDICATOR_MAX];
static int s_count;

static void led_write(led_t *l, bool on)
{
    l->on = on;
    gpio_set_level(l->cfg.gpio, on ? l->cfg.active_level : !l->cfg.active_level);
}

static uint64_t next_delay_us(const led_t *l)
{
    uint32_t lo = l->cfg.min_ms, hi = l->cfg.max_ms;
    uint32_t ms = lo + (hi > lo ? esp_random() % (hi - lo + 1) : 0);
    return (uint64_t)ms * 1000;
}

static void blink_cb(void *arg)
{
    led_t *l = (led_t *)arg;
    if (!l->active)
    {
        led_write(l, false);
        return; /* khong hen lai -> dung */
    }
    led_write(l, !l->on);
    esp_timer_start_once(l->timer, next_delay_us(l));
}

esp_err_t indicator_init(const indicator_led_config_t *cfg, int count)
{
    if (s_count)
        return ESP_ERR_INVALID_STATE;
    if (!cfg || count <= 0 || count > INDICATOR_MAX)
        return ESP_ERR_INVALID_ARG;

    for (int i = 0; i < count; i++)
    {
        led_t *l = &s_led[i];
        l->cfg = cfg[i];
        if (l->cfg.min_ms < BLINK_MIN_MS)
            l->cfg.min_ms = BLINK_MIN_MS;
        if (l->cfg.max_ms > BLINK_MAX_MS || l->cfg.max_ms == 0)
            l->cfg.max_ms = BLINK_MAX_MS;
        if (l->cfg.max_ms < l->cfg.min_ms)
            l->cfg.max_ms = l->cfg.min_ms;
        if (l->cfg.gpio < 0)
            continue;

        gpio_reset_pin(l->cfg.gpio);
        gpio_set_direction(l->cfg.gpio, GPIO_MODE_OUTPUT);
        led_write(l, false);

        const esp_timer_create_args_t ta = {.callback = blink_cb, .arg = l, .name = l->cfg.name ? l->cfg.name : "led"};
        esp_err_t err = esp_timer_create(&ta, &l->timer);
        if (err != ESP_OK)
            return err;
        ESP_LOGI(TAG, "%s: GPIO%d (sang muc %d), nhay ngau nhien %u..%u ms", ta.name, l->cfg.gpio,
                 l->cfg.active_level, l->cfg.min_ms, l->cfg.max_ms);
    }
    s_count = count;
    return ESP_OK;
}

void indicator_set_active(int id, bool active)
{
    if (id < 0 || id >= s_count || !s_led[id].timer)
        return;
    led_t *l = &s_led[id];
    if (l->active == active)
        return;
    l->active = active;
    if (active)
    {
        esp_timer_stop(l->timer); /* phong khi timer cu chua chay het */
        esp_timer_start_once(l->timer, next_delay_us(l));
    }
    /* tat: lan goi blink_cb tiep theo se tat LED va dung timer (<= 300 ms) */
}