#include "sd_log.h"
#include "sd_card.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *TAG = "sd_log";

#define RING_SIZE (16 * 1024)
#define LINE_MAX_LEN 256
#define WRITE_BUF_SIZE 4096
#define FLUSH_MS 2000
#define CLEAN_PERIOD_MS (60 * 60 * 1000) /* don file cu moi gio */
#define MIN_FREE_PERCENT 5
#define VALID_EPOCH 1700000000

static RingbufHandle_t s_ring = NULL;
static vprintf_like_t s_orig_vprintf = NULL;
static TaskHandle_t s_task = NULL;
static volatile uint32_t s_dropped = 0;
static uint32_t s_dropped_reported = 0;
static int s_keep_days = 180;
static char s_buf[WRITE_BUF_SIZE];
static size_t s_buf_len = 0;

/* ================= hook ESP_LOG ================= */

static bool time_valid(void)
{
    return time(NULL) > VALID_EPOCH;
}

/* Bo ma mau ANSI "\033[0;32m" ... "\033[0m" */
static size_t strip_ansi(char *s, size_t n)
{
    size_t w = 0;
    for (size_t r = 0; r < n; r++)
    {
        if (s[r] == '\033' && r + 1 < n && s[r + 1] == '[')
        {
            r += 2;
            while (r < n && !isalpha((unsigned char)s[r]))
                r++;
            continue;
        }
        s[w++] = s[r];
    }
    return w;
}

static int log_vprintf(const char *fmt, va_list args)
{
    va_list copy;
    va_copy(copy, args);
    int ret = s_orig_vprintf ? s_orig_vprintf(fmt, args) : vprintf(fmt, args);

    /* Log cua chinh task ghi the khong dua lai vao ring (tranh vong lap khi the loi) */
    if (s_ring && xTaskGetCurrentTaskHandle() != s_task)
    {
        char line[LINE_MAX_LEN];
        int p = 0;
        if (time_valid())
        {
            time_t now = time(NULL);
            struct tm tm;
            localtime_r(&now, &tm);
            p = (int)strftime(line, sizeof(line), "%Y-%m-%d %H:%M:%S ", &tm);
        }
        else
        {
            p = snprintf(line, sizeof(line), "+%llu ", (unsigned long long)(esp_timer_get_time() / 1000000));
        }
        int n = vsnprintf(line + p, sizeof(line) - p, fmt, copy);
        if (n > 0)
        {
            size_t len = (size_t)p + ((size_t)n < sizeof(line) - p ? (size_t)n : sizeof(line) - p - 1);
            len = strip_ansi(line, len);
            if (len && line[len - 1] != '\n' && len < sizeof(line))
                line[len++] = '\n';
            if (xRingbufferSend(s_ring, line, len, 0) != pdTRUE)
                s_dropped++;
        }
    }
    va_end(copy);
    return ret;
}

/* ================= ghi the ================= */

static void file_name_for_now(char *out, size_t len)
{
    if (!time_valid())
    {
        snprintf(out, len, "00000000.LOG");
        return;
    }
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(out, len, "%Y%m%d.LOG", &tm);
}

static void write_out(void)
{
    if (s_buf_len == 0)
        return;
    if (!sd_card_lock(1000))
        return; /* giu lai lan sau */

    if (!sd_card_is_mounted())
    {
        /* khong co the: bo phan dang cho, dem so dong */
        for (size_t i = 0; i < s_buf_len; i++)
            if (s_buf[i] == '\n')
                s_dropped++;
        s_buf_len = 0;
        sd_card_unlock();
        return;
    }

    char dir[32], path[48], name[16];
    snprintf(dir, sizeof(dir), "%s/" SD_LOG_DIR, sd_card_mount_point());
    file_name_for_now(name, sizeof(name));
    snprintf(path, sizeof(path), "%s/%s", dir, name);

    bool ok = false;
    if (sd_card_mkdir(dir))
    {
        FILE *f = fopen(path, "a");
        if (f)
        {
            uint32_t d = s_dropped;
            if (d != s_dropped_reported)
            {
                fprintf(f, "### sd_log: da bo %lu dong log (ring day / khong co the)\n",
                        (unsigned long)(d - s_dropped_reported));
                s_dropped_reported = d;
            }
            ok = fwrite(s_buf, 1, s_buf_len, f) == s_buf_len;
            if (fclose(f) != 0)
                ok = false;
        }
    }
    if (!ok)
        sd_card_report_error();
    s_buf_len = 0;
    sd_card_unlock();
}

/* ================= don file cu ================= */

static bool is_log_name(const char *n)
{
    if (strlen(n) != 12 || strcasecmp(n + 8, ".LOG") != 0)
        return false;
    for (int i = 0; i < 8; i++)
        if (!isdigit((unsigned char)n[i]))
            return false;
    return true;
}

/* Xoa file cu hon keep_days; neu the con < MIN_FREE_PERCENT thi xoa them file cu nhat */
static void cleanup(void)
{
    if (!sd_card_lock(2000))
        return;
    if (!sd_card_is_mounted())
    {
        sd_card_unlock();
        return;
    }
    char dir[32];
    snprintf(dir, sizeof(dir), "%s/" SD_LOG_DIR, sd_card_mount_point());

    char limit[9] = "00000000";
    if (time_valid())
    {
        time_t t = time(NULL) - (time_t)s_keep_days * 86400;
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(limit, sizeof(limit), "%Y%m%d", &tm);
    }

    for (int round = 0; round < 50; round++)
    {
        DIR *d = opendir(dir);
        if (!d)
            break;
        char oldest[16] = "";
        int removed = 0;
        struct dirent *e;
        while ((e = readdir(d)) != NULL)
        {
            if (!is_log_name(e->d_name) || strncmp(e->d_name, "00000000", 8) == 0)
                continue;
            if (time_valid() && strncmp(e->d_name, limit, 8) < 0)
            {
                char p[64];
                snprintf(p, sizeof(p), "%s/%.12s", dir, e->d_name);
                if (unlink(p) == 0)
                {
                    removed++;
                    ESP_LOGI(TAG, "xoa log cu %s", e->d_name);
                }
                continue;
            }
            if (!oldest[0] || strcmp(e->d_name, oldest) < 0)
                strlcpy(oldest, e->d_name, sizeof(oldest));
        }
        closedir(d);

        uint64_t total = 0, free_b = 0;
        if (removed == 0 && sd_card_get_space(&total, &free_b) && total &&
            free_b * 100 / total < MIN_FREE_PERCENT && oldest[0])
        {
            char p[64];
            snprintf(p, sizeof(p), "%s/%s", dir, oldest);
            unlink(p);
            ESP_LOGW(TAG, "the gan day -> xoa log %s", oldest);
            continue; /* kiem tra lai dung luong */
        }
        break;
    }
    sd_card_unlock();
}

static void log_task(void *arg)
{
    int64_t last_flush = esp_timer_get_time() / 1000;
    int64_t last_clean = -CLEAN_PERIOD_MS + 30000; /* lan don dau: 30 giay sau khoi dong */
    for (;;)
    {
        if (s_buf_len >= WRITE_BUF_SIZE)
        {
            write_out();
            if (s_buf_len >= WRITE_BUF_SIZE) /* van khong ghi duoc -> bo */
                s_buf_len = 0;
        }
        size_t len = 0;
        char *item = (char *)xRingbufferReceiveUpTo(s_ring, &len, pdMS_TO_TICKS(500), WRITE_BUF_SIZE - s_buf_len);
        if (item)
        {
            memcpy(s_buf + s_buf_len, item, len);
            s_buf_len += len;
            vRingbufferReturnItem(s_ring, item);
        }
        int64_t now = esp_timer_get_time() / 1000;
        if (s_buf_len >= WRITE_BUF_SIZE - LINE_MAX_LEN || (s_buf_len && now - last_flush >= FLUSH_MS))
        {
            write_out();
            last_flush = now;
        }
        if (now - last_clean >= CLEAN_PERIOD_MS)
        {
            cleanup();
            last_clean = now;
        }
    }
}

/* ================= API ================= */

esp_err_t sd_log_init(int keep_days)
{
    if (s_ring)
        return ESP_OK;
    if (keep_days > 0)
        s_keep_days = keep_days;
    s_ring = xRingbufferCreate(RING_SIZE, RINGBUF_TYPE_BYTEBUF);
    if (!s_ring)
        return ESP_ERR_NO_MEM;
    if (xTaskCreatePinnedToCore(log_task, "sd_log", 4096, NULL, 1, &s_task, 1) != pdPASS)
        return ESP_ERR_NO_MEM;
    s_orig_vprintf = esp_log_set_vprintf(log_vprintf);
    ESP_LOGI(TAG, "ghi log vao the: %s/" SD_LOG_DIR ", giu %d ngay", sd_card_mount_point(), s_keep_days);
    return ESP_OK;
}

void sd_log_flush(void)
{
    if (!s_ring)
        return;
    /* doi task ghi het ring (toi da 3 giay) */
    for (int i = 0; i < 30; i++)
    {
        UBaseType_t waiting = 0;
        vRingbufferGetInfo(s_ring, NULL, NULL, NULL, NULL, &waiting);
        if (waiting == 0)
            break;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    vTaskDelay(pdMS_TO_TICKS(FLUSH_MS + 200));
}

uint32_t sd_log_dropped(void)
{
    return s_dropped;
}

int sd_log_list(void (*cb)(const char *name, uint32_t size, void *ctx), void *ctx)
{
    int n = 0;
    if (!sd_card_lock(2000))
        return 0;
    if (sd_card_is_mounted())
    {
        char dir[32];
        snprintf(dir, sizeof(dir), "%s/" SD_LOG_DIR, sd_card_mount_point());
        DIR *d = opendir(dir);
        if (d)
        {
            struct dirent *e;
            while ((e = readdir(d)) != NULL)
            {
                if (!is_log_name(e->d_name))
                    continue;
                char p[64];
                struct stat st;
                snprintf(p, sizeof(p), "%s/%.12s", dir, e->d_name);
                if (stat(p, &st) != 0)
                    continue;
                if (cb)
                    cb(e->d_name, (uint32_t)st.st_size, ctx);
                n++;
            }
            closedir(d);
        }
    }
    sd_card_unlock();
    return n;
}

bool sd_log_path(const char *name, char *out, size_t out_len)
{
    if (!name || !is_log_name(name))
        return false; /* chan "../" va ten la */
    snprintf(out, out_len, "%s/" SD_LOG_DIR "/%s", sd_card_mount_point(), name);
    return true;
}
