#include "net_manage.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "net_mgr";

ESP_EVENT_DEFINE_BASE(NETMGR_EVENT);

static volatile bool s_online = false;
static esp_netif_t *s_netif = NULL;
static uint32_t s_online_since = 0, s_offline_since = 0;
static int s_unreachable = 0;
static uint32_t s_restarts = 0;
static esp_timer_handle_t s_watch = NULL;

static uint32_t uptime_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

static void on_gsm_state(bool up, esp_netif_t *netif)
{
    if (up)
    {
        s_netif = netif;
        s_online = true;
        s_online_since = uptime_s();
        s_unreachable = 0;
        /* AP (nap FW) khong co Internet: luon dat PPP lam route mac dinh */
        esp_netif_set_default_netif(netif);
        ESP_LOGI(TAG, "ONLINE qua 4G");
        esp_event_post(NETMGR_EVENT, NETMGR_EVENT_ONLINE, &netif, sizeof(netif), 0);
    }
    else
    {
        s_online = false;
        s_netif = NULL;
        s_offline_since = uptime_s();
        ESP_LOGW(TAG, "OFFLINE");
        esp_event_post(NETMGR_EVENT, NETMGR_EVENT_OFFLINE, NULL, 0, 0);
    }
}

/* Mat mang qua lau -> khoi dong lai ca mach (module / UART treo ma reset rieng khong cuu duoc) */
static void watch_cb(void *arg)
{
#if NET_MGR_OFFLINE_REBOOT_MIN > 0
    if (!s_online && uptime_s() - s_offline_since > NET_MGR_OFFLINE_REBOOT_MIN * 60)
    {
        ESP_LOGE(TAG, "mat mang lien tuc %d phut -> khoi dong lai mach", NET_MGR_OFFLINE_REBOOT_MIN);
        vTaskDelay(pdMS_TO_TICKS(1000)); /* cho UART in xong log */
        esp_restart();
    }
#endif
}

esp_err_t net_manager_init(const net_gsm_config_t *gsm_cfg)
{
    esp_err_t err = net_gsm_init(gsm_cfg);
    if (err != ESP_OK)
        return err;
    net_gsm_set_state_cb(on_gsm_state);
    s_offline_since = uptime_s();

    const esp_timer_create_args_t ta = {.callback = watch_cb, .name = "net_watch"};
    if (esp_timer_create(&ta, &s_watch) == ESP_OK)
        esp_timer_start_periodic(s_watch, 60ULL * 1000000);

    net_gsm_start();
    return ESP_OK;
}

bool net_manager_is_online(void)
{
    return s_online;
}

esp_netif_t *net_manager_get_default_netif(void)
{
    return s_online ? s_netif : NULL;
}

void net_manager_get_status(net_manager_status_t *out)
{
    if (!out)
        return;
    out->online = s_online;
    out->online_since_s = s_online_since;
    out->offline_since_s = s_offline_since;
    out->restarts = s_restarts;
    net_gsm_get_status(&out->gsm);
}

void net_manager_report_unreachable(void)
{
    if (!s_online)
        return;
    if (++s_unreachable >= NET_MGR_UNREACHABLE_RESTART)
    {
        s_unreachable = 0;
        s_restarts++;
        ESP_LOGW(TAG, "co IP 4G nhung khong toi duoc server %d lan lien tiep -> reset module",
                 NET_MGR_UNREACHABLE_RESTART);
        net_gsm_restart();
    }
}

void net_manager_report_reachable(void)
{
    s_unreachable = 0;
}