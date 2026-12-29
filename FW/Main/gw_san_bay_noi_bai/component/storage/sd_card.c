#include "sd_card.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

static const char *TAG = "sd_card";

#define SD_POLL_MS 1000
#define SD_RETRY_MOUNT_MS 10000 /* mount loi -> 10 giay sau moi thu lai */
#define SD_CD_STABLE_COUNT 2    /* chan CD phai on dinh 2 lan doc lien tiep (chong rung khi cam) */

static sd_card_config_t s_cfg;
static char s_mount[16] = "/sdcard";
static SemaphoreHandle_t s_lock = NULL;
static sdmmc_card_t *s_card = NULL;
static volatile bool s_mounted = false;
static volatile bool s_error = false;
static int64_t s_next_try_ms = 0;
static sd_card_event_cb_t s_cb = NULL;
static void *s_cb_ctx = NULL;
static bool s_fail_reported = false; /* da bao MOUNT_FAILED cho lan cam the nay */

static int64_t now_ms(void)
{
    return (int64_t)xTaskGetTickCount() * portTICK_PERIOD_MS;
}

static void notify(sd_card_event_t ev)
{
    sd_card_event_cb_t cb = s_cb;
    if (cb)
        cb(ev, s_cb_ctx);
}

void sd_card_set_event_cb(sd_card_event_cb_t cb, void *ctx)
{
    s_cb_ctx = ctx;
    s_cb = cb;
}

/* Keo CS len muc 1 (the khong duoc chon) truoc khi bus SPI chay: mot so the khoi dong on dinh hon.
 * Driver sdspi se lay lai chan CS khi mount. */
static void cs_idle_high(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << s_cfg.cs_gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    gpio_set_level(s_cfg.cs_gpio, 1);
}

bool sd_card_is_present(void)
{
    if (s_cfg.cd_gpio < 0)
        return true;
    return gpio_get_level(s_cfg.cd_gpio) == s_cfg.cd_active_level;
}

bool sd_card_is_mounted(void)
{
    return s_mounted;
}

const char *sd_card_mount_point(void)
{
    return s_mount;
}

bool sd_card_lock(uint32_t timeout_ms)
{
    if (!s_lock)
        return false;
    return xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void sd_card_unlock(void)
{
    if (s_lock)
        xSemaphoreGiveRecursive(s_lock);
}

void sd_card_report_error(void)
{
    if (s_mounted && !s_error)
        ESP_LOGW(TAG, "loi doc/ghi the -> se mount lai");
    s_error = true;
}

bool sd_card_get_space(uint64_t *total_bytes, uint64_t *free_bytes)
{
    if (!s_mounted)
        return false;
    uint64_t t = 0, f = 0;
    if (esp_vfs_fat_info(s_mount, &t, &f) != ESP_OK)
        return false;
    if (total_bytes)
        *total_bytes = t;
    if (free_bytes)
        *free_bytes = f;
    return true;
}

bool sd_card_mkdir(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0)
        return S_ISDIR(st.st_mode);
    if (mkdir(path, 0775) == 0 || errno == EEXIST)
        return true;
    ESP_LOGE(TAG, "mkdir %s loi errno=%d", path, errno);
    return false;
}

static esp_err_t do_mount(void)
{
    esp_vfs_fat_sdmmc_mount_config_t mcfg = {
        .format_if_mount_failed = false,
        .max_files = 6,
        .allocation_unit_size = 16 * 1024,
    };
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = s_cfg.host;
    host.max_freq_khz = s_cfg.max_freq_khz ? (int)s_cfg.max_freq_khz : 20000;

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = s_cfg.host;
    slot.gpio_cs = s_cfg.cs_gpio;
    slot.gpio_cd = SDSPI_SLOT_NO_CD; /* CD doc bang GPIO o tren */

    esp_err_t err = esp_vfs_fat_sdspi_mount(s_mount, &host, &slot, &mcfg, &s_card);
    if (err != ESP_OK)
    {
        s_card = NULL;
        ESP_LOGE(TAG, "mount the loi: %s%s", esp_err_to_name(err),
                 err == ESP_FAIL ? " (the chua format FAT32?)" : "");
        return err;
    }
    s_mounted = true;
    s_error = false;
    uint64_t total = 0, free_b = 0;
    sd_card_get_space(&total, &free_b);
    ESP_LOGI(TAG, "da mount the %s: %s (%s), %u kHz, %llu MB, trong %llu MB", s_mount, s_card->cid.name,
             (s_card->ocr & (1UL << 30)) ? "SDHC/SDXC" : "SDSC", (unsigned)s_card->max_freq_khz,
             (unsigned long long)(total >> 20), (unsigned long long)(free_b >> 20));
    return ESP_OK;
}

static void do_unmount(const char *why)
{
    if (!s_mounted)
        return;
    s_mounted = false;
    esp_vfs_fat_sdcard_unmount(s_mount, s_card);
    s_card = NULL;
    ESP_LOGW(TAG, "da unmount the (%s)", why);
}

static void sd_task(void *arg)
{
    bool last = sd_card_is_present();
    int stable = SD_CD_STABLE_COUNT;
    for (;;)
    {
        bool p = sd_card_is_present();
        stable = (p == last) ? stable + 1 : 0;
        last = p;

        if (stable >= SD_CD_STABLE_COUNT)
        {
            int ev = -1;
            if (sd_card_lock(5000))
            {
                if (!p)
                {
                    if (s_mounted)
                    {
                        do_unmount("rut the");
                        ev = SD_CARD_EVENT_REMOVED;
                    }
                    s_fail_reported = false; /* lan cam sau bao lai neu loi */
                    s_next_try_ms = 0;
                }
                else if (s_mounted && s_error)
                {
                    do_unmount("loi doc/ghi");
                    s_next_try_ms = now_ms() + 2000;
                    ev = SD_CARD_EVENT_IO_ERROR;
                }
                else if (!s_mounted && now_ms() >= s_next_try_ms)
                {
                    cs_idle_high();
                    if (do_mount() == ESP_OK)
                    {
                        s_fail_reported = false;
                        ev = SD_CARD_EVENT_MOUNTED;
                    }
                    else
                    {
                        s_next_try_ms = now_ms() + SD_RETRY_MOUNT_MS;
                        if (!s_fail_reported)
                        {
                            s_fail_reported = true;
                            ev = SD_CARD_EVENT_MOUNT_FAILED;
                        }
                    }
                }
                sd_card_unlock();
            }
            if (ev >= 0)
                notify((sd_card_event_t)ev); /* ngoai lock */
        }
        vTaskDelay(pdMS_TO_TICKS(SD_POLL_MS));
    }
}

esp_err_t sd_card_init(const sd_card_config_t *cfg)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    if (s_lock)
        return ESP_OK;
    s_cfg = *cfg;
    if (cfg->mount_point)
        strlcpy(s_mount, cfg->mount_point, sizeof(s_mount));

    s_lock = xSemaphoreCreateRecursiveMutex();

    if (s_cfg.cd_gpio >= 0)
    {
        gpio_config_t io = {
            .pin_bit_mask = 1ULL << s_cfg.cd_gpio,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&io);
    }

    cs_idle_high();
    vTaskDelay(pdMS_TO_TICKS(200)); /* cho the on dinh nguon voi CS = 1 */

    spi_bus_config_t bus = {
        .mosi_io_num = s_cfg.mosi_gpio,
        .miso_io_num = s_cfg.miso_gpio,
        .sclk_io_num = s_cfg.sck_gpio,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    esp_err_t err = spi_bus_initialize(s_cfg.host, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        ESP_LOGE(TAG, "spi_bus_initialize loi: %s", esp_err_to_name(err));
        return err;
    }

    /* Mount ngay luc khoi dong (de log khoi dong vao the som nhat) */
    if (sd_card_is_present())
    {
        sd_card_lock(portMAX_DELAY);
        esp_err_t m = do_mount();
        if (m != ESP_OK)
        {
            s_next_try_ms = now_ms() + SD_RETRY_MOUNT_MS;
            s_fail_reported = true;
        }
        sd_card_unlock();
        notify(m == ESP_OK ? SD_CARD_EVENT_MOUNTED : SD_CARD_EVENT_MOUNT_FAILED);
    }
    else
    {
        ESP_LOGW(TAG, "khong co the nho");
    }

    if (xTaskCreatePinnedToCore(sd_task, "sd_card", 4096, NULL, 2, NULL, 1) != pdPASS)
        return ESP_ERR_NO_MEM;
    return ESP_OK;
}