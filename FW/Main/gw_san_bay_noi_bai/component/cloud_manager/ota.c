/* OTA tu server: lenh MQTT R/cmd/ota -> tai .bin qua HTTP(S) -> kiem tra -> nap. Xem ota.h */
#include "ota.h"
#include "cloud_manager.h"
#include "net_update_fw.h"

#include <stdio.h>
#include <string.h>
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"
#include "nvs.h"

static const char *TAG = "ota";

#define NVS_NS "ota"
#define ID_LEN 32
#define URL_LEN 256
#define VER_LEN 32
#define TASK_STACK 8192
#define READ_CHUNK 4096

typedef struct
{
    char id[ID_LEN];
    char url[URL_LEN];
    char ver[VER_LEN];
    uint32_t size;
    uint8_t sha256[32];
    bool force;
} ota_job_t;

static ota_config_t s_cfg;
static volatile bool s_busy;
static bool s_pending_verify; /* firmware dang chay la ban nap tu server, cho xac nhan */
static bool s_report_rollback;
static bool s_report_success;
static char s_pend_id[ID_LEN];
static ota_job_t s_job;
static esp_timer_handle_t s_verify_timer;

/* ================= tien ich ================= */

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static bool parse_hex32(const char *s, uint8_t out[32])
{
    if (!s || strlen(s) != 64)
        return false;
    for (int i = 0; i < 32; i++)
    {
        int h = hexval(s[2 * i]), l = hexval(s[2 * i + 1]);
        if (h < 0 || l < 0)
            return false;
        out[i] = (uint8_t)(h << 4 | l);
    }
    return true;
}

static void to_hex(const uint8_t *b, int n, char *out)
{
    for (int i = 0; i < n; i++)
        sprintf(out + 2 * i, "%02x", b[i]);
}

/* So sanh khong phu thuoc thoi gian (chong do chu ky) */
static bool ct_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++)
        d |= a[i] ^ b[i];
    return d == 0;
}

static const char *running_version(void)
{
    return esp_app_get_description()->version;
}

static void report(const char *id, const char *state, int pct, const char *ver, const char *err)
{
    char p[384];
    snprintf(p, sizeof(p), "{\"v\":1,\"id\":\"%s\",\"state\":\"%s\",\"pct\":%d,\"fw\":\"%s\",\"ver\":\"%s\",\"err\":\"%s\"}",
             id ? id : "", state, pct, running_version(), ver ? ver : "", err ? err : "");
    ESP_LOGI(TAG, "%s %s %d%% %s", id ? id : "", state, pct, err ? err : "");
    cloud_manager_publish("ota", p, 1, true);
}

/* ================= NVS ================= */

static void nvs_get(const char *key, char *out, size_t cap)
{
    out[0] = 0;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK)
        return;
    size_t len = cap;
    if (nvs_get_str(h, key, out, &len) != ESP_OK)
        out[0] = 0;
    nvs_close(h);
}

static void nvs_set(const char *key, const char *val)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return;
    if (val)
        nvs_set_str(h, key, val);
    else
        nvs_erase_key(h, key);
    nvs_commit(h);
    nvs_close(h);
}

/* ================= HMAC ================= */

static bool check_sig(const ota_job_t *j, const char *sig_hex)
{
    uint8_t sig[32], mac[32];
    if (!s_cfg.hmac_key || !s_cfg.hmac_key[0] || !parse_hex32(sig_hex, sig))
        return false;
    char sha_hex[65];
    to_hex(j->sha256, 32, sha_hex);
    char msg[ID_LEN + URL_LEN + VER_LEN + 96];
    int n = snprintf(msg, sizeof(msg), "%s|%s|%s|%lu|%s|%d", j->id, j->url, j->ver, (unsigned long)j->size, sha_hex,
                     j->force ? 1 : 0);
    if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t *)s_cfg.hmac_key,
                        strlen(s_cfg.hmac_key), (const uint8_t *)msg, n, mac) != 0)
        return false;
    return ct_equal(mac, sig, 32);
}

/* ================= tai + nap ================= */

static esp_err_t sha256_of_partition(const esp_partition_t *p, uint32_t size, uint8_t out[32])
{
    uint8_t *buf = malloc(READ_CHUNK);
    if (!buf)
        return ESP_ERR_NO_MEM;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    esp_err_t err = ESP_OK;
    for (uint32_t off = 0; off < size; off += READ_CHUNK)
    {
        uint32_t n = size - off < READ_CHUNK ? size - off : READ_CHUNK;
        if ((err = esp_partition_read(p, off, buf, n)) != ESP_OK)
            break;
        mbedtls_sha256_update(&c, buf, n);
    }
    mbedtls_sha256_finish(&c, out);
    mbedtls_sha256_free(&c);
    free(buf);
    return err;
}

static void ota_task(void *arg)
{
    ota_job_t *j = &s_job;
    const char *err_msg = NULL;
    esp_https_ota_handle_t h = NULL;
    const bool https = strncmp(j->url, "https://", 8) == 0;

    esp_http_client_config_t http = {
        .url = j->url,
        .timeout_ms = 20000,
        .keep_alive_enable = true,
        .buffer_size = 4096,
        .buffer_size_tx = 4096, /* link chuyen huong cua GitHub (ky ten) dai ~1000+ ky tu */
        .crt_bundle_attach = https ? esp_crt_bundle_attach : NULL,
    };
    esp_https_ota_config_t oc = {
        .http_config = &http,
        .partial_http_download = true, /* tai tung doan: 4G rot giua chung van tiep duoc */
        .max_http_request_size = 64 * 1024,
    };

    report(j->id, "accepted", 0, j->ver, NULL);
    esp_err_t err = esp_https_ota_begin(&oc, &h);
    if (err != ESP_OK)
    {
        /* ghi ro ma loi de biet la khong ket noi duoc, sai duong dan (HTTP 404) hay server khong ho tro Range */
        static char em[96];
        snprintf(em, sizeof(em), "khong ket noi / tai duoc file (kiem tra url) - %s", esp_err_to_name(err));
        err_msg = em;
        goto fail;
    }

    /* Kiem tra thong tin trong file truoc khi tai het */
    esp_app_desc_t d;
    if (esp_https_ota_get_img_desc(h, &d) != ESP_OK)
    {
        err_msg = "file khong phai firmware ESP32";
        goto fail;
    }
    if (strncmp(d.project_name, esp_app_get_description()->project_name, sizeof(d.project_name)) != 0)
    {
        err_msg = "sai project (khong phai firmware gateway)";
        goto fail;
    }
    if (strncmp(d.version, j->ver, sizeof(d.version)) != 0)
    {
        err_msg = "phien ban trong file khac 'ver' cua lenh";
        goto fail;
    }

    int total = esp_https_ota_get_image_size(h);
    if (total > 0 && (uint32_t)total != j->size)
    {
        err_msg = "kich thuoc file khac 'size' cua lenh";
        goto fail;
    }

    int last_pct = -1;
    while ((err = esp_https_ota_perform(h)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS)
    {
        int got = esp_https_ota_get_image_len_read(h);
        int pct = (int)((int64_t)got * 100 / j->size);
        if (pct / 10 != last_pct / 10)
        {
            last_pct = pct;
            report(j->id, "downloading", pct, j->ver, NULL);
        }
    }
    if (err != ESP_OK || !esp_https_ota_is_complete_data_received(h))
    {
        err_msg = "tai file bi gian doan";
        goto fail;
    }
    if ((uint32_t)esp_https_ota_get_image_len_read(h) != j->size)
    {
        err_msg = "so byte tai ve khac 'size' cua lenh";
        goto fail;
    }

    /* SHA-256 ca file (doc lai tu flash) */
    report(j->id, "verifying", 100, j->ver, NULL);
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    uint8_t sha[32];
    if (!part || sha256_of_partition(part, j->size, sha) != ESP_OK || !ct_equal(sha, j->sha256, 32))
    {
        err_msg = "sai SHA-256 (file hong hoac khong dung file)";
        goto fail;
    }

    err = esp_https_ota_finish(h); /* kiem tra anh + dat phan vung khoi dong */
    h = NULL;
    if (err != ESP_OK)
    {
        err_msg = (err == ESP_ERR_OTA_VALIDATE_FAILED) ? "anh firmware khong hop le" : "khong ghi duoc phan vung";
        goto fail_noabort;
    }

    /* Nho lenh de sau khi khoi dong lai bao ket qua */
    nvs_set("pend_id", j->id);
    nvs_set("pend_ver", j->ver);
    report(j->id, "rebooting", 100, j->ver, NULL);
    vTaskDelay(pdMS_TO_TICKS(2000)); /* cho goi MQTT di het */
    esp_restart();

fail:
    if (h)
        esp_https_ota_abort(h);
fail_noabort:
    report(j->id, "failed", 0, j->ver, err_msg);
    s_busy = false;
    vTaskDelete(NULL);
}

/* ================= lenh tu server ================= */

static const char *json_str(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static void on_cmd(const char *name, const char *data, int len)
{
    if (strcmp(name, "ota") != 0)
        return;

    cJSON *o = cJSON_ParseWithLength(data, len);
    const char *id = o ? json_str(o, "id") : NULL;
    const char *reason = NULL;
    ota_job_t j = {0};

    if (!o)
    {
        reason = "lenh khong phai JSON";
        goto reject;
    }
    const char *url = json_str(o, "url"), *ver = json_str(o, "ver"), *sha = json_str(o, "sha256"),
               *sig = json_str(o, "sig");
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(o, "size");
    if (!id || !url || !ver || !sha || !sig || !cJSON_IsNumber(size) || size->valuedouble <= 0)
    {
        reason = "thieu truong (id, url, ver, size, sha256, sig)";
        goto reject;
    }
    if (strlen(id) >= ID_LEN || strlen(url) >= URL_LEN || strlen(ver) >= VER_LEN || !parse_hex32(sha, j.sha256))
    {
        reason = "truong qua dai hoac sha256 sai dinh dang";
        goto reject;
    }
    strcpy(j.id, id);
    strcpy(j.url, url);
    strcpy(j.ver, ver);
    j.size = (uint32_t)size->valuedouble;
    j.force = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "force"));

    if (!check_sig(&j, sig))
    {
        reason = "sai chu ky (kiem tra OTA_HMAC_KEY)";
        goto reject;
    }
    if (strncmp(url, "https://", 8) != 0 && !(s_cfg.allow_http && strncmp(url, "http://", 7) == 0))
    {
        reason = s_cfg.allow_http ? "url phai la http:// hoac https://" : "url phai la https://";
        goto reject;
    }
    char last[ID_LEN];
    nvs_get("last_id", last, sizeof(last));
    if (strcmp(last, id) == 0)
    {
        reason = "ma lenh da dung (moi lan nap dung id moi)";
        goto reject;
    }
    if (!j.force && strcmp(ver, running_version()) == 0)
    {
        reason = "trung phien ban dang chay (dat force = true de nap lai)";
        goto reject;
    }
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part || j.size > part->size)
    {
        reason = "file lon hon phan vung OTA";
        goto reject;
    }
    if (s_busy || s_pending_verify || net_update_fw_in_progress())
    {
        reason = "dang nap firmware hoac dang cho xac nhan ban vua nap";
        goto reject;
    }

    /* Hop le: chay task tai (khong tai trong task MQTT) */
    nvs_set("last_id", id);
    s_job = j;
    s_busy = true;
    if (xTaskCreatePinnedToCore(ota_task, "ota", TASK_STACK, NULL, 3, NULL, 0) != pdPASS)
    {
        s_busy = false;
        reason = "thieu bo nho";
        goto reject;
    }
    ESP_LOGW(TAG, "bat dau nap %s tu %s (%lu byte)", j.ver, j.url, (unsigned long)j.size);
    cJSON_Delete(o);
    return;

reject:
    report(id, "rejected", 0, NULL, reason);
    cJSON_Delete(o);
}

/* ================= xac nhan firmware moi ================= */

static void on_connected(void)
{
    if (s_pending_verify)
    {
        /* Firmware moi ket noi duoc server -> on dinh -> xac nhan, khong quay ve ban cu */
        if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK)
        {
            s_pending_verify = false;
            if (s_verify_timer)
                esp_timer_stop(s_verify_timer);
            report(s_pend_id, "success", 100, running_version(), NULL);
            nvs_set("pend_id", NULL);
            nvs_set("pend_ver", NULL);
            ESP_LOGW(TAG, "firmware %s nap tu server: da xac nhan", running_version());
        }
    }
    else if (s_report_success)
    {
        s_report_success = false;
        report(s_pend_id, "success", 100, running_version(), NULL);
        nvs_set("pend_id", NULL);
        nvs_set("pend_ver", NULL);
    }
    else if (s_report_rollback)
    {
        s_report_rollback = false;
        report(s_pend_id, "failed", 0, NULL, "firmware moi khong ket noi duoc server, da quay ve ban cu");
        nvs_set("pend_id", NULL);
        nvs_set("pend_ver", NULL);
    }
}

static void verify_timeout_cb(void *arg)
{
    if (!s_pending_verify)
        return;
    /* Khoi dong lai khi chua xac nhan -> bootloader quay ve firmware cu */
    ESP_LOGE(TAG, "firmware moi khong ket noi duoc server sau %d s -> khoi dong lai, quay ve ban cu",
             s_cfg.verify_timeout_s);
    esp_restart();
}

esp_err_t ota_init(const ota_config_t *cfg)
{
    if (!cfg)
        return ESP_ERR_INVALID_ARG;
    s_cfg = *cfg;
    if (!s_cfg.verify_timeout_s)
        s_cfg.verify_timeout_s = 300;
    if (!s_cfg.hmac_key || strlen(s_cfg.hmac_key) < 16)
        ESP_LOGE(TAG, "OTA_HMAC_KEY qua ngan / chua dat -> se tu choi moi lenh OTA");

    nvs_get("pend_id", s_pend_id, sizeof(s_pend_id));
    if (s_pend_id[0])
    {
        char pend_ver[VER_LEN];
        nvs_get("pend_ver", pend_ver, sizeof(pend_ver));
        esp_ota_img_states_t st;
        const esp_partition_t *run = esp_ota_get_running_partition();
        bool pending = esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;

        if (pending && strcmp(pend_ver, running_version()) == 0)
        {
            s_pending_verify = true;
            const esp_timer_create_args_t ta = {.callback = verify_timeout_cb, .name = "ota_verify"};
            if (esp_timer_create(&ta, &s_verify_timer) == ESP_OK)
                esp_timer_start_once(s_verify_timer, (uint64_t)s_cfg.verify_timeout_s * 1000000ULL);
            ESP_LOGW(TAG, "firmware %s vua nap tu server: cho ket noi server trong %d s de xac nhan",
                     running_version(), s_cfg.verify_timeout_s);
        }
        else if (strcmp(pend_ver, running_version()) != 0)
        {
            /* dang chay ban cu (bootloader da quay ve) -> bao that bai khi co server */
            s_report_rollback = true;
            ESP_LOGE(TAG, "nap %s that bai, dang chay lai ban %s", pend_ver, running_version());
        }
        else
        {
            /* da xac nhan tu truoc nhung chua kip bao */
            s_report_success = true;
        }
    }

    cloud_manager_set_cmd_cb(on_cmd);
    cloud_manager_set_connected_cb(on_connected);
    ESP_LOGI(TAG, "san sang nhan lenh %s/cmd/ota%s", cloud_manager_topic_root(), s_cfg.allow_http ? " (cho phep http://)" : "");
    return ESP_OK;
}

bool ota_in_progress(void)
{
    return s_busy;
}

bool ota_remote_pending_verify(void)
{
    return s_pending_verify;
}