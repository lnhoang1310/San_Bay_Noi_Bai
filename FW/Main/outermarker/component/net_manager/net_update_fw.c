#include "net_update_fw.h"
#include "device_id.h"

#include "esp_wifi.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "cJSON.h"
#include "lwip/sockets.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>
#include <time.h>

static const char *TAG = "update_fw";

/* Trang web nhung vao firmware (network_manager/CMakeLists.txt: EMBED_TXTFILES) */
extern const char fw_html_start[] asm("_binary_update_fw_html_start");
extern const char fw_html_end[] asm("_binary_update_fw_html_end");
extern const char fw_css_start[] asm("_binary_update_fw_css_start");
extern const char fw_css_end[] asm("_binary_update_fw_css_end");
extern const char fw_js_start[] asm("_binary_update_fw_js_start");
extern const char fw_js_end[] asm("_binary_update_fw_js_end");

#define ADMIN_TOKEN_TTL_US (15LL * 60 * 1000000)
#define ADMIN_MAX_FAIL 5
#define ADMIN_LOCK_US (60LL * 1000000)
#define OTA_BUF_SIZE 4096
#define DNS_PORT 53
#define DNS_BUF 512

static net_update_fw_config_t s_cfg;
static httpd_handle_t s_httpd = NULL;
static esp_netif_t *s_ap = NULL;
static uint32_t s_ap_ip = 0;
static char s_ap_url[32];
static volatile bool s_ota_running = false;
static volatile int s_clients = 0;
static volatile bool s_ap_running = false;
static int64_t s_last_client_us = 0;

static char s_token[33];
static int64_t s_token_used_us = 0;
static int s_fail_count = 0;
static int64_t s_lock_until_us = 0;

/* ================= tien ich HTTP ================= */

static esp_err_t send_json(httpd_req_t *req, cJSON *root)
{
    char *s = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!s)
        return httpd_resp_send_500(req);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, s);
    free(s);
    return err;
}

static esp_err_t send_ok(httpd_req_t *req, bool ok, const char *msg)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", ok);
    if (msg)
        cJSON_AddStringToObject(r, "msg", msg);
    return send_json(req, r);
}

static esp_err_t send_embedded(httpd_req_t *req, const char *type, const char *start, const char *end)
{
    httpd_resp_set_type(req, type);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, start, end - start - 1); /* EMBED_TXTFILES them '\0' */
}

static esp_err_t h_root(httpd_req_t *req)
{
    return send_embedded(req, "text/html; charset=utf-8", fw_html_start, fw_html_end);
}
static esp_err_t h_css(httpd_req_t *req)
{
    return send_embedded(req, "text/css", fw_css_start, fw_css_end);
}
static esp_err_t h_js(httpd_req_t *req)
{
    return send_embedded(req, "application/javascript", fw_js_start, fw_js_end);
}

static cJSON *read_json_body(httpd_req_t *req)
{
    char buf[256];
    int total = req->content_len;
    if (total <= 0 || total >= (int)sizeof(buf))
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
        return NULL;
    }
    int got = 0;
    while (got < total)
    {
        int r = httpd_req_recv(req, buf + got, total - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT)
            continue;
        if (r <= 0)
            return NULL;
        got += r;
    }
    buf[got] = 0;
    cJSON *j = cJSON_Parse(buf);
    if (!j)
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad json");
    return j;
}

/* ================= dang nhap ================= */

static bool secure_eq(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    unsigned char d = (unsigned char)(la != lb);
    for (size_t i = 0; i < la; i++)
        d |= (unsigned char)(a[i] ^ b[i % (lb ? lb : 1)]);
    return d == 0;
}

static bool token_ok(const char *tok)
{
    int64_t now = esp_timer_get_time();
    if (s_token[0] && tok && now - s_token_used_us < ADMIN_TOKEN_TTL_US && secure_eq(tok, s_token))
    {
        s_token_used_us = now;
        return true;
    }
    return false;
}

/* Token o header X-Token hoac ?token=. false -> da tra 401 */
static bool admin_check(httpd_req_t *req)
{
    char tok[40] = {0};
    bool ok = false;
    if (httpd_req_get_hdr_value_str(req, "X-Token", tok, sizeof(tok)) == ESP_OK)
    {
        ok = token_ok(tok);
    }
    else
    {
        char q[96];
        if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
            httpd_query_key_value(q, "token", tok, sizeof(tok)) == ESP_OK)
            ok = token_ok(tok);
    }
    if (!ok)
    {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"Phiên đăng nhập đã hết hạn, nhập lại mật khẩu.\"}");
    }
    return ok;
}

static esp_err_t h_login(httpd_req_t *req)
{
    cJSON *j = read_json_body(req);
    if (!j)
        return ESP_OK;
    const cJSON *jp = cJSON_GetObjectItem(j, "password");
    const char *pw = cJSON_IsString(jp) ? jp->valuestring : "";
    int64_t now = esp_timer_get_time();
    esp_err_t ret;

    if (now < s_lock_until_us)
    {
        char m[96];
        snprintf(m, sizeof(m), "Nhập sai quá nhiều lần, thử lại sau %d giây.",
                 (int)((s_lock_until_us - now) / 1000000 + 1));
        ret = send_ok(req, false, m);
    }
    else if (!s_cfg.admin_password || !secure_eq(pw, s_cfg.admin_password))
    {
        if (++s_fail_count >= ADMIN_MAX_FAIL)
        {
            s_fail_count = 0;
            s_lock_until_us = now + ADMIN_LOCK_US;
            ESP_LOGW(TAG, "sai mat khau %d lan -> khoa %lld giay", ADMIN_MAX_FAIL, ADMIN_LOCK_US / 1000000);
        }
        ret = send_ok(req, false, "Sai mật khẩu.");
    }
    else
    {
        s_fail_count = 0;
        uint8_t rnd[16];
        esp_fill_random(rnd, sizeof(rnd));
        for (int i = 0; i < 16; i++)
            sprintf(s_token + 2 * i, "%02x", rnd[i]);
        s_token_used_us = now;
        ESP_LOGW(TAG, "dang nhap trang nap firmware");
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", true);
        cJSON_AddStringToObject(r, "token", s_token);
        ret = send_json(req, r);
    }
    cJSON_Delete(j);
    return ret;
}

/* ================= trang thai ================= */

static esp_err_t h_status(httpd_req_t *req)
{
    cJSON *r = cJSON_CreateObject();
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *run = esp_ota_get_running_partition();

    cJSON_AddStringToObject(r, "id", device_id_get());
    cJSON_AddStringToObject(r, "fw", s_cfg.fw_version ? s_cfg.fw_version : app->version);
    cJSON_AddStringToObject(r, "hw", s_cfg.hw_version ? s_cfg.hw_version : "");
    cJSON_AddStringToObject(r, "project", app->project_name);
    char build[40];
    snprintf(build, sizeof(build), "%s %s", app->date, app->time);
    cJSON_AddStringToObject(r, "build", build);
    cJSON_AddStringToObject(r, "idf", esp_get_idf_version());
    cJSON_AddStringToObject(r, "part", run ? run->label : "?");
    cJSON_AddNumberToObject(r, "uptime", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(r, "heap", (double)esp_get_free_heap_size());
    cJSON_AddNumberToObject(r, "psram", (double)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    cJSON_AddNumberToObject(r, "clients", s_clients);

    /* Phan rieng cua ung dung (trang thai do, ket noi gateway) */
    if (s_cfg.status_cb)
        s_cfg.status_cb(r);

    return send_json(req, r);
}

/* ================= nap firmware ================= */

static void reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1500)); /* de trang web nhan phan hoi */
    esp_restart();
}

static void schedule_reboot(void)
{
    xTaskCreate(reboot_task, "reboot", 3072, NULL, 5, NULL);
}

/* Kiem tra phan dau file .bin: dung chip, dung project. err = thong bao tieng Viet */
static bool check_image(const uint8_t *buf, size_t len, char *err, size_t err_len)
{
    size_t need = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);
    if (len < need)
    {
        snprintf(err, err_len, "File quá nhỏ, không phải firmware.");
        return false;
    }
    const esp_image_header_t *ih = (const esp_image_header_t *)buf;
    if (ih->magic != ESP_IMAGE_HEADER_MAGIC)
    {
        snprintf(err, err_len, "File không phải firmware ESP32 (.bin của ứng dụng).");
        return false;
    }
    if (ih->chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID)
    {
        snprintf(err, err_len, "Firmware dành cho chip khác (không phải ESP32-S3).");
        return false;
    }
    const esp_app_desc_t *nd =
        (const esp_app_desc_t *)(buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t));
    if (nd->magic_word != ESP_APP_DESC_MAGIC_WORD)
    {
        snprintf(err, err_len, "Không đọc được thông tin firmware (có thể là file bootloader / bảng phân vùng).");
        return false;
    }
    const esp_app_desc_t *cur = esp_app_get_description();
    if (strncmp(nd->project_name, cur->project_name, sizeof(nd->project_name)) != 0)
    {
        snprintf(err, err_len, "Sai firmware: file là \"%.32s\", mạch này cần \"%.32s\".", nd->project_name,
                 cur->project_name);
        return false;
    }
    ESP_LOGW(TAG, "firmware moi: %s ver %s build %s %s", nd->project_name, nd->version, nd->date, nd->time);
    return true;
}

static esp_err_t h_ota(httpd_req_t *req)
{
    if (!admin_check(req))
        return ESP_OK;
    if (s_ota_running)
        return send_ok(req, false, "Đang nạp firmware từ phiên khác.");

    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    int total = req->content_len;
    if (!part)
        return send_ok(req, false, "Không có phân vùng OTA (kiểm tra partitions.csv).");
    if (total <= 0 || (size_t)total > part->size)
        return send_ok(req, false, "Kích thước file không hợp lệ.");

    uint8_t *buf = malloc(OTA_BUF_SIZE);
    if (!buf)
        return send_ok(req, false, "Thiếu bộ nhớ.");

    s_ota_running = true;
    ESP_LOGW(TAG, "bat dau nap firmware %d byte vao %s", total, part->label);

    esp_ota_handle_t h = 0;
    bool begun = false, ok = false;
    char err[160] = "Lỗi không xác định.";
    int got = 0, fill = 0, timeouts = 0, last_pct = -1;
    bool checked = false;

    while (got < total)
    {
        int want = OTA_BUF_SIZE - fill;
        if (want > total - got)
            want = total - got;
        int r = httpd_req_recv(req, (char *)buf + fill, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT)
        {
            if (++timeouts > 6)
            {
                snprintf(err, sizeof(err), "Mất kết nối khi đang tải file lên.");
                goto done;
            }
            continue;
        }
        if (r <= 0)
        {
            snprintf(err, sizeof(err), "Mất kết nối khi đang tải file lên.");
            goto done;
        }
        timeouts = 0;
        got += r;
        fill += r;

        /* gom du phan dau file roi moi kiem tra */
        if (!checked && fill < 1024 && got < total)
            continue;
        if (!checked)
        {
            if (!check_image(buf, fill, err, sizeof(err)))
                goto done;
            checked = true;
            esp_err_t e = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &h);
            if (e != ESP_OK)
            {
                snprintf(err, sizeof(err), "Không mở được phân vùng OTA: %s", esp_err_to_name(e));
                goto done;
            }
            begun = true;
        }
        esp_err_t e = esp_ota_write(h, buf, fill);
        if (e != ESP_OK)
        {
            snprintf(err, sizeof(err), "Ghi flash lỗi: %s", esp_err_to_name(e));
            goto done;
        }
        fill = 0;
        int pct = (int)((int64_t)got * 100 / total);
        if (pct / 10 != last_pct / 10)
        {
            ESP_LOGI(TAG, "nap firmware %d%%", pct);
            last_pct = pct;
        }
    }

    if (!checked)
    {
        snprintf(err, sizeof(err), "File quá nhỏ, không phải firmware.");
        goto done;
    }
    esp_err_t e = esp_ota_end(h);
    begun = false;
    if (e != ESP_OK)
    {
        snprintf(err, sizeof(err), e == ESP_ERR_OTA_VALIDATE_FAILED ? "File firmware bị hỏng (kiểm tra lỗi)."
                                                                    : "Kết thúc nạp lỗi: %s",
                 esp_err_to_name(e));
        goto done;
    }
    e = esp_ota_set_boot_partition(part);
    if (e != ESP_OK)
    {
        snprintf(err, sizeof(err), "Không đặt được phân vùng khởi động: %s", esp_err_to_name(e));
        goto done;
    }
    ok = true;

done:
    if (begun)
        esp_ota_abort(h);
    free(buf);
    s_ota_running = false;
    if (ok)
    {
        ESP_LOGW(TAG, "nap firmware xong -> khoi dong lai");
        send_ok(req, true, "Nạp xong, mạch đang khởi động lại…");
        schedule_reboot();
    }
    else
    {
        ESP_LOGE(TAG, "nap firmware that bai: %s", err);
        /* con du lieu chua doc -> dong ket noi sau khi tra loi */
        httpd_resp_set_hdr(req, "Connection", "close");
        send_ok(req, false, err);
    }
    return ESP_OK;
}

/* Cau hinh rieng cua ung dung (vd nguong ADC) - can dang nhap */
static esp_err_t h_config(httpd_req_t *req)
{
    if (!admin_check(req))
        return ESP_OK;
    if (!s_cfg.config_cb)
        return send_ok(req, false, "Mạch không hỗ trợ cấu hình.");
    cJSON *j = read_json_body(req);
    if (!j)
        return ESP_OK;
    char msg[160] = "";
    bool ok = s_cfg.config_cb(j, msg, sizeof(msg));
    cJSON_Delete(j);
    return send_ok(req, ok, msg[0] ? msg : (ok ? "Đã lưu." : "Lỗi."));
}

static esp_err_t h_reboot(httpd_req_t *req)
{
    if (!admin_check(req))
        return ESP_OK;
    ESP_LOGW(TAG, "khoi dong lai theo yeu cau tu trang web");
    send_ok(req, true, "Mạch đang khởi động lại…");
    schedule_reboot();
    return ESP_OK;
}

/* ================= captive portal ================= */

static esp_err_t h_404(httpd_req_t *req, httpd_err_code_t err)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", s_ap_url);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "Redirect");
}

static void dns_task(void *arg)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0)
    {
        ESP_LOGE(TAG, "DNS: khong tao duoc socket");
        vTaskDelete(NULL);
        return;
    }
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(DNS_PORT)};
    addr.sin_addr.s_addr = s_ap_ip; /* chi nghe tren AP, khong tra loi phia 4G */
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        ESP_LOGE(TAG, "DNS: bind cong 53 loi");
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    static uint8_t buf[DNS_BUF];
    for (;;)
    {
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        int n = recvfrom(sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &flen);
        if (n < 12)
            continue;
        if ((buf[2] & 0x80) || buf[4] != 0 || buf[5] != 1)
            continue;

        int p = 12;
        while (p < n && buf[p] != 0)
        {
            if (buf[p] & 0xC0)
                break;
            p += buf[p] + 1;
        }
        if (p >= n || buf[p] != 0 || p + 5 > n)
            continue;
        p += 1;
        uint16_t qtype = (buf[p] << 8) | buf[p + 1];
        p += 4;

        buf[2] = 0x84 | (buf[2] & 0x01);
        buf[3] = 0x80;
        buf[6] = buf[7] = buf[8] = buf[9] = buf[10] = buf[11] = 0;
        int len = p;
        if (qtype == 1 && len + 16 <= (int)sizeof(buf))
        {
            buf[7] = 1;
            uint8_t *a = buf + len;
            a[0] = 0xC0; a[1] = 0x0C;
            a[2] = 0; a[3] = 1;
            a[4] = 0; a[5] = 1;
            a[6] = 0; a[7] = 0; a[8] = 0; a[9] = 60;
            a[10] = 0; a[11] = 4;
            memcpy(a + 12, &s_ap_ip, 4);
            len += 16;
        }
        sendto(sock, buf, len, 0, (struct sockaddr *)&from, flen);
    }
}

/* ================= WiFi AP ================= */

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == WIFI_EVENT_AP_START || id == WIFI_EVENT_AP_STOP)
    {
        s_ap_running = (id == WIFI_EVENT_AP_START);
        if (!s_ap_running)
            s_clients = 0;
        ESP_LOGI(TAG, "AP %s", s_ap_running ? "dang phat" : "da tat");
        if (s_cfg.ap_state_cb)
            s_cfg.ap_state_cb(s_ap_running);
    }
    else if (id == WIFI_EVENT_AP_STACONNECTED)
    {
        wifi_event_ap_staconnected_t *e = data;
        s_clients++;
        s_last_client_us = esp_timer_get_time();
        ESP_LOGI(TAG, "may " MACSTR " vao AP (%d may)", MAC2STR(e->mac), s_clients);
    }
    else if (id == WIFI_EVENT_AP_STADISCONNECTED)
    {
        wifi_event_ap_stadisconnected_t *e = data;
        if (s_clients > 0)
            s_clients--;
        s_last_client_us = esp_timer_get_time();
        ESP_LOGI(TAG, "may " MACSTR " roi AP (%d may)", MAC2STR(e->mac), s_clients);
    }
}

static void auto_off_cb(void *arg)
{
    if (s_cfg.auto_off_min <= 0 || s_clients > 0 || s_ota_running)
        return;
    if (esp_timer_get_time() - s_last_client_us > (int64_t)s_cfg.auto_off_min * 60 * 1000000)
    {
        ESP_LOGW(TAG, "khong ai dung AP %d phut -> tat AP (khoi dong lai mach de bat lai)", s_cfg.auto_off_min);
        esp_wifi_stop();
        esp_timer_stop(*(esp_timer_handle_t *)arg);
    }
}

static esp_err_t start_ap(void)
{
    s_ap = esp_netif_create_default_wifi_ap();
    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&wcfg);
    if (err != ESP_OK)
        return err;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL);

    wifi_config_t ap = {0};
    const char *id = device_id_get(); /* 12 ky tu hex */
    int sl = snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "%s%s", s_cfg.ssid_prefix ? s_cfg.ssid_prefix : "GW-",
                      id + 8);
    ap.ap.ssid_len = sl;
    const char *pw = s_cfg.ap_password ? s_cfg.ap_password : "";
    strlcpy((char *)ap.ap.password, pw, sizeof(ap.ap.password));
    ap.ap.channel = s_cfg.channel > 0 ? s_cfg.channel : 6;
    ap.ap.max_connection = 3;
    ap.ap.authmode = strlen(pw) >= 8 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ap.ap.pmf_cfg.required = false;
    if (ap.ap.authmode == WIFI_AUTH_OPEN)
        ESP_LOGW(TAG, "mat khau AP < 8 ky tu -> AP KHONG MAT KHAU");

    if ((err = esp_wifi_set_mode(WIFI_MODE_AP)) != ESP_OK || (err = esp_wifi_set_config(WIFI_IF_AP, &ap)) != ESP_OK ||
        (err = esp_wifi_start()) != ESP_OK)
        return err;
    esp_wifi_set_ps(WIFI_PS_NONE);

    esp_netif_ip_info_t ip = {0};
    esp_netif_get_ip_info(s_ap, &ip);
    if (ip.ip.addr == 0)
        IP4_ADDR(&ip.ip, 192, 168, 4, 1);
    s_ap_ip = ip.ip.addr;
    snprintf(s_ap_url, sizeof(s_ap_url), "http://" IPSTR "/", IP2STR(&ip.ip));

    /* Android 11+/iOS 14+: DHCP option 114 bao thang dia chi trang */
    static char uri[24];
    snprintf(uri, sizeof(uri), "http://" IPSTR, IP2STR(&ip.ip));
    esp_netif_dhcps_stop(s_ap);
    esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, uri, strlen(uri));
    esp_netif_dhcps_start(s_ap);

    ESP_LOGI(TAG, "AP nap firmware: SSID \"%s\", trang %s", (char *)ap.ap.ssid, s_ap_url);
    return ESP_OK;
}

static esp_err_t start_http(void)
{
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 8192;
    c.max_open_sockets = 4;
    c.lru_purge_enable = true;
    c.max_uri_handlers = 10;
    c.core_id = 0;
    c.recv_wait_timeout = 10;
    c.send_wait_timeout = 10;

    esp_err_t err = httpd_start(&s_httpd, &c);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "httpd_start loi: %s", esp_err_to_name(err));
        return err;
    }
    static const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = h_root},
        {.uri = "/update_fw.css", .method = HTTP_GET, .handler = h_css},
        {.uri = "/update_fw.js", .method = HTTP_GET, .handler = h_js},
        {.uri = "/api/status", .method = HTTP_GET, .handler = h_status},
        {.uri = "/api/login", .method = HTTP_POST, .handler = h_login},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = h_ota},
        {.uri = "/api/reboot", .method = HTTP_POST, .handler = h_reboot},
        {.uri = "/api/config", .method = HTTP_POST, .handler = h_config},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++)
        httpd_register_uri_handler(s_httpd, &uris[i]);
    httpd_register_err_handler(s_httpd, HTTPD_404_NOT_FOUND, h_404);

    esp_log_level_set("httpd_uri", ESP_LOG_ERROR);
    esp_log_level_set("httpd_txrx", ESP_LOG_ERROR);
    esp_log_level_set("httpd_parse", ESP_LOG_ERROR);
    return ESP_OK;
}

/* ================= API ================= */

esp_err_t net_update_fw_start(const net_update_fw_config_t *cfg)
{
    if (s_httpd)
        return ESP_OK;
    if (cfg)
        s_cfg = *cfg;

    esp_err_t err = start_ap();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "bat AP loi: %s", esp_err_to_name(err));
        return err;
    }
    err = start_http();
    if (err != ESP_OK)
        return err;
    if (xTaskCreatePinnedToCore(dns_task, "fw_dns", 3072, NULL, 4, NULL, 0) != pdPASS)
        ESP_LOGE(TAG, "khong tao duoc task DNS -> may se khong tu mo trang");

    s_last_client_us = esp_timer_get_time();
    if (s_cfg.auto_off_min > 0)
    {
        static esp_timer_handle_t t;
        const esp_timer_create_args_t ta = {.callback = auto_off_cb, .arg = &t, .name = "ap_off"};
        if (esp_timer_create(&ta, &t) == ESP_OK)
            esp_timer_start_periodic(t, 30ULL * 1000000);
    }
    return ESP_OK;
}

bool net_update_fw_in_progress(void)
{
    return s_ota_running;
}

bool net_update_fw_ap_running(void)
{
    return s_ap_running;
}

int net_update_fw_clients(void)
{
    return s_clients;
}