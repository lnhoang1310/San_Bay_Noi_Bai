#include "gw_manager.h"
#include "uart_bus.h"
#include "mesure_manager.h"

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "gw_link";

#define RX_BUF_LEN 128
#define READ_SLICE_MS 20
#define TASK_STACK 4096
#define TASK_PRIO 7 /* cao hon task do: tra loi gateway nhanh */

static gw_manager_config_t s_cfg;
static gw_link_cb_t s_link_cb;
static volatile gw_link_status_t s_st;

/* Du lieu gui gateway: ON/OFF cua 2 LED may phat + 2 cong tac СЕТЬ I / II */
static void build_status(omp_status_t *st)
{
    mesure_channel_t c;
    st->tx1_on = mesure_manager_get(MM_CH_TX1, &c) && c.on;
    st->tx2_on = mesure_manager_get(MM_CH_TX2, &c) && c.on;
    st->net1_on = mesure_manager_get(MM_CH_NET1, &c) && c.on;
    st->net2_on = mesure_manager_get(MM_CH_NET2, &c) && c.on;
}

static void handle_request(uint8_t cmd, uint8_t seq)
{
    uint8_t out[OMP_RESP_MAX];
    size_t n;
    if (cmd == OMP_CMD_STATUS)
    {
        omp_status_t st;
        build_status(&st);
        n = omp_build_status(seq, &st, out, sizeof(out));
    }
    else
    {
        n = omp_build_nack(cmd, seq, out, sizeof(out));
        s_st.nacks++;
        ESP_LOGW(TAG, "lenh 0x%02X khong ho tro", cmd);
    }
    uart_bus_write(s_cfg.uart_num, out, n, 100);
}

static void set_online(bool online)
{
    if (s_st.online == online)
        return;
    s_st.online = online;
    if (online)
        ESP_LOGI(TAG, "gateway: KET NOI");
    else
        ESP_LOGW(TAG, "gateway: MAT KET NOI (khong co lenh hoi %lu ms)", (unsigned long)s_cfg.link_timeout_ms);
    if (s_link_cb)
        s_link_cb(online);
}

static void gw_task(void *arg)
{
    uint8_t buf[RX_BUF_LEN];
    size_t len = 0;
    const int64_t timeout_us = (int64_t)s_cfg.link_timeout_ms * 1000;

    for (;;)
    {
        int n = uart_bus_read(s_cfg.uart_num, buf + len, sizeof(buf) - len, READ_SLICE_MS);
        if (n > 0)
        {
            len += n;
            for (;;)
            {
                uint8_t cmd, seq;
                size_t used = 0;
                omp_result_t r = omp_find_request(buf, len, &cmd, &seq, &used);
                if (used)
                {
                    memmove(buf, buf + used, len - used);
                    len -= used;
                }
                if (r != OMP_OK)
                    break;
                s_st.requests++;
                s_st.last_rx_us = esp_timer_get_time();
                handle_request(cmd, seq);
                set_online(true);
            }
            if (len == sizeof(buf)) /* day bo dem ma khong co khung: bo bot */
            {
                memmove(buf, buf + sizeof(buf) / 2, sizeof(buf) / 2);
                len = sizeof(buf) / 2;
            }
        }
        if (s_st.online && esp_timer_get_time() - s_st.last_rx_us > timeout_us)
            set_online(false);
    }
}

esp_err_t gw_manager_init(const gw_manager_config_t *cfg, gw_link_cb_t link_cb)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    s_cfg = *cfg;
    if (!s_cfg.link_timeout_ms)
        s_cfg.link_timeout_ms = 3000;
    s_link_cb = link_cb;

    const uart_bus_config_t ucfg = {
        .port = s_cfg.uart_num,
        .tx_gpio = s_cfg.tx_gpio,
        .rx_gpio = s_cfg.rx_gpio,
        .baud = s_cfg.baud ? s_cfg.baud : 9600,
        .parity = UART_PARITY_DISABLE,
        .stop = UART_STOP_BITS_1,
        .rx_buffer_size = 1024,
    };
    esp_err_t err = uart_bus_init(&ucfg);
    if (err != ESP_OK)
        return err;

    if (xTaskCreatePinnedToCore(gw_task, "gw_link", TASK_STACK, NULL, TASK_PRIO, NULL, 1) != pdPASS)
        return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "cho lenh hoi tu gateway, dia chi OM 0x%02X", OMP_ADDR_OM);
    return ESP_OK;
}

void gw_manager_get_status(gw_link_status_t *out)
{
    out->online = s_st.online;
    out->requests = s_st.requests;
    out->nacks = s_st.nacks;
    out->last_rx_us = s_st.last_rx_us;
}