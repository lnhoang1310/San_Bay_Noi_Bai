#include "net_manager.h"
#include "esp_log.h"

static const char *TAG = "net_mgr";

esp_err_t net_manager_start(const net_update_fw_config_t *cfg)
{
    esp_err_t err = net_update_fw_start(cfg);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "khong bat duoc AP nap firmware: %s", esp_err_to_name(err));
    return err;
}

bool net_manager_ap_running(void)
{
    return net_update_fw_ap_running();
}

int net_manager_ap_clients(void)
{
    return net_update_fw_clients();
}