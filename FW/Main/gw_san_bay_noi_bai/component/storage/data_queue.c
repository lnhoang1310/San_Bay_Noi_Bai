#include "data_queue.h"
#include "fram.h"
#include "sd_card.h"
#include "crc.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *TAG = "data_queue";

/* ================= Bo tri FRAM =================
 * 0x0000 hdr A | 0x0020 hdr B | 0x0040 spool A | 0x0060 spool B | 0x0080..0x00BF du phong
 * 0x00C0..0x00FF vung ung dung | 0x0100..0x7FFF du lieu vong tron */
#define ADDR_HDR_A 0x0000
#define ADDR_HDR_B 0x0020
#define ADDR_SP_A 0x0040
#define ADDR_SP_B 0x0060
#define DATA_START 0x0100
#define DATA_SIZE (FRAM_SIZE_BYTES - DATA_START)

#define HDR_MAGIC 0x46514844u /* "DHQF" */
#define SP_MAGIC 0x4C4F5053u  /* "SPOL" */
#define REC_MAGIC 0xA55Au
#define REC_HDR_SIZE 8

#define SEG_MAX_BYTES (256 * 1024)          /* 1 file doan tren SD */
#define REFILL_BELOW (DATA_SIZE / 2)        /* FRAM dung duoi muc nay moi nap tu SD ve */
#define REFILL_BATCH 64                     /* so ban ghi toi da moi lan nap */
#define TASK_PERIOD_MS 2000
#define CAP_CHECK_MS 60000
#define SD_MIN_FREE_BYTES (50ull * 1024 * 1024)

typedef struct
{
    uint32_t magic;
    uint32_t seq;
    uint32_t head; /* offset ghi tiep (0..DATA_SIZE-1) */
    uint32_t tail; /* offset ban ghi cu nhat */
    uint32_t used; /* so byte dang dung */
    uint32_t count;
    uint32_t rsv;
    uint32_t crc;
} dq_hdr_t;

typedef struct
{
    uint32_t magic;
    uint32_t seq;
    uint32_t rd_file; /* file dang doc */
    uint32_t rd_off;  /* vi tri doc trong rd_file */
    uint32_t wr_file; /* file dang ghi */
    uint32_t rsv1;
    uint32_t rsv2;
    uint32_t crc;
} sp_hdr_t;

typedef struct __attribute__((packed))
{
    uint16_t magic;
    uint16_t len;
    uint32_t crc;
} rec_hdr_t;

_Static_assert(sizeof(dq_hdr_t) == 32, "dq_hdr_t phai 32 byte");
_Static_assert(sizeof(sp_hdr_t) == 32, "sp_hdr_t phai 32 byte");
_Static_assert(sizeof(rec_hdr_t) == REC_HDR_SIZE, "rec_hdr_t phai 8 byte");

static SemaphoreHandle_t s_lock = NULL;
static TaskHandle_t s_task = NULL;
static bool s_fram_ok = false;
static uint8_t *s_ram = NULL; /* thay FRAM khi khong co chip */
static dq_hdr_t s_hdr;
static sp_hdr_t s_sp;
static bool s_sp_scanned = false; /* da quet thu muc SD sau lan mount gan nhat */
static uint32_t s_wr_size = 0;    /* kich thuoc file dang ghi */
static uint64_t s_sd_bytes = 0;
static uint32_t s_dropped = 0, s_pushed = 0;
static uint16_t s_max_rec = 1024;
static uint32_t s_max_sd_mb = 1024;
static char s_dir[40];
static uint8_t *s_tmp = NULL; /* buffer 1 ban ghi cho task nap SD */
static bool s_spill_logged = false;

/* ================= truy cap FRAM / RAM ================= */

static esp_err_t mem_rd(uint32_t addr, void *b, size_t n)
{
    if (s_fram_ok)
        return fram_read((uint16_t)addr, b, n);
    memcpy(b, s_ram + addr, n);
    return ESP_OK;
}

static esp_err_t mem_wr(uint32_t addr, const void *b, size_t n)
{
    if (s_fram_ok)
        return fram_write((uint16_t)addr, b, n);
    memcpy(s_ram + addr, b, n);
    return ESP_OK;
}

static esp_err_t ring_rd(uint32_t off, void *b, size_t n)
{
    off %= DATA_SIZE;
    size_t first = DATA_SIZE - off;
    if (n <= first)
        return mem_rd(DATA_START + off, b, n);
    esp_err_t err = mem_rd(DATA_START + off, b, first);
    if (err == ESP_OK)
        err = mem_rd(DATA_START, (uint8_t *)b + first, n - first);
    return err;
}

static esp_err_t ring_wr(uint32_t off, const void *b, size_t n)
{
    off %= DATA_SIZE;
    size_t first = DATA_SIZE - off;
    if (n <= first)
        return mem_wr(DATA_START + off, b, n);
    esp_err_t err = mem_wr(DATA_START + off, b, first);
    if (err == ESP_OK)
        err = mem_wr(DATA_START, (const uint8_t *)b + first, n - first);
    return err;
}

static uint32_t crc_of(const void *p, size_t n)
{
    return crc_compute((const uint8_t *)p, n);
}

/* ================= header hang doi FRAM (2 ban sao luan phien) ================= */

static bool hdr_valid(const dq_hdr_t *h)
{
    if (h->magic != HDR_MAGIC || h->crc != crc_of(h, offsetof(dq_hdr_t, crc)))
        return false;
    if (h->head >= DATA_SIZE || h->tail >= DATA_SIZE || h->used > DATA_SIZE)
        return false;
    return ((h->tail + h->used) % DATA_SIZE) == h->head && (h->used == 0) == (h->count == 0);
}

static void hdr_save(void)
{
    s_hdr.magic = HDR_MAGIC;
    s_hdr.seq++;
    s_hdr.crc = crc_of(&s_hdr, offsetof(dq_hdr_t, crc));
    if (mem_wr((s_hdr.seq & 1) ? ADDR_HDR_B : ADDR_HDR_A, &s_hdr, sizeof(s_hdr)) != ESP_OK)
        ESP_LOGE(TAG, "ghi header FRAM loi");
}

static void hdr_reset(void)
{
    uint32_t seq = s_hdr.seq;
    memset(&s_hdr, 0, sizeof(s_hdr));
    s_hdr.seq = seq;
    hdr_save();
}

static void hdr_load(void)
{
    dq_hdr_t a, b;
    bool va = mem_rd(ADDR_HDR_A, &a, sizeof(a)) == ESP_OK && hdr_valid(&a);
    bool vb = mem_rd(ADDR_HDR_B, &b, sizeof(b)) == ESP_OK && hdr_valid(&b);
    if (va && vb)
        s_hdr = ((int32_t)(a.seq - b.seq) > 0) ? a : b;
    else if (va)
        s_hdr = a;
    else if (vb)
        s_hdr = b;
    else
    {
        ESP_LOGW(TAG, "FRAM chua co hang doi (lan dau / FRAM moi) -> tao moi");
        memset(&s_hdr, 0, sizeof(s_hdr));
        hdr_save();
        hdr_save(); /* ghi ca 2 ban sao */
        return;
    }
    ESP_LOGI(TAG, "FRAM: %lu ban ghi, %lu/%u byte", (unsigned long)s_hdr.count, (unsigned long)s_hdr.used,
             (unsigned)DATA_SIZE);
}

/* ================= trang thai SD (cung luu trong FRAM) ================= */

static bool sp_valid(const sp_hdr_t *h)
{
    return h->magic == SP_MAGIC && h->crc == crc_of(h, offsetof(sp_hdr_t, crc)) && h->rd_file <= h->wr_file &&
           h->wr_file < 10000000;
}

static void sp_save(void)
{
    s_sp.magic = SP_MAGIC;
    s_sp.seq++;
    s_sp.crc = crc_of(&s_sp, offsetof(sp_hdr_t, crc));
    if (mem_wr((s_sp.seq & 1) ? ADDR_SP_B : ADDR_SP_A, &s_sp, sizeof(s_sp)) != ESP_OK)
        ESP_LOGE(TAG, "ghi trang thai SD vao FRAM loi");
}

static bool sp_load(void)
{
    sp_hdr_t a, b;
    bool va = mem_rd(ADDR_SP_A, &a, sizeof(a)) == ESP_OK && sp_valid(&a);
    bool vb = mem_rd(ADDR_SP_B, &b, sizeof(b)) == ESP_OK && sp_valid(&b);
    if (va && vb)
        s_sp = ((int32_t)(a.seq - b.seq) > 0) ? a : b;
    else if (va)
        s_sp = a;
    else if (vb)
        s_sp = b;
    else
    {
        memset(&s_sp, 0, sizeof(s_sp));
        s_sp.rd_file = s_sp.wr_file = 1;
        return false;
    }
    return true;
}

static void seg_path(uint32_t n, char *out, size_t len)
{
    snprintf(out, len, "%s/Q%07lu.BIN", s_dir, (unsigned long)n);
}

static bool spool_pending(void)
{
    return s_sp.rd_file < s_sp.wr_file || s_sp.rd_off < s_wr_size;
}

static bool is_seg_name(const char *n, uint32_t *num)
{
    if (strlen(n) != 12 || (n[0] != 'Q' && n[0] != 'q') || strcasecmp(n + 8, ".BIN") != 0)
        return false;
    uint32_t v = 0;
    for (int i = 1; i < 8; i++)
    {
        if (!isdigit((unsigned char)n[i]))
            return false;
        v = v * 10 + (n[i] - '0');
    }
    *num = v;
    return true;
}

/* Quet thu muc SD sau khi mount (goi khi giu ca 2 lock). Tinh lai s_sd_bytes, s_wr_size. */
static void spool_scan(bool sp_from_fram)
{
    if (!sd_card_mkdir(s_dir))
        return;
    uint32_t mn = UINT32_MAX, mx = 0;
    uint64_t total = 0;
    DIR *d = opendir(s_dir);
    if (d)
    {
        struct dirent *e;
        while ((e = readdir(d)) != NULL)
        {
            uint32_t n;
            if (!is_seg_name(e->d_name, &n))
                continue;
            char p[64];
            struct stat st;
            snprintf(p, sizeof(p), "%s/%.12s", s_dir, e->d_name);
            if (stat(p, &st) != 0)
                continue;
            if (n < mn)
                mn = n;
            if (n > mx)
                mx = n;
            if (!sp_from_fram || n >= s_sp.rd_file)
                total += st.st_size;
        }
        closedir(d);
    }

    if (mx == 0)
    {
        /* khong co file nao: SD rong */
        uint32_t next = s_sp.wr_file ? s_sp.wr_file : 1;
        s_sp.rd_file = s_sp.wr_file = next;
        s_sp.rd_off = 0;
        s_wr_size = 0;
        s_sd_bytes = 0;
    }
    else
    {
        if (!sp_from_fram || s_sp.wr_file < mx || s_sp.rd_file < mn)
        {
            /* FRAM khong co trang thai (FRAM moi / RAM) hoac the khac: doc lai tu file cu nhat */
            if (!sp_from_fram || s_sp.rd_file < mn)
            {
                s_sp.rd_file = mn;
                s_sp.rd_off = 0;
            }
            if (s_sp.wr_file < mx)
                s_sp.wr_file = mx;
        }
        /* Luon bat dau file ghi MOI: file cu co the bi ghi do dang luc mat dien */
        s_sp.wr_file = (s_sp.wr_file > mx ? s_sp.wr_file : mx) + 1;
        s_wr_size = 0;
        s_sd_bytes = total > s_sp.rd_off ? total - s_sp.rd_off : 0;
    }
    sp_save();
    s_sp_scanned = true;
    if (spool_pending())
        ESP_LOGW(TAG, "SD con ~%llu KB du lieu cho gui (file %lu..%lu)", (unsigned long long)(s_sd_bytes >> 10),
                 (unsigned long)s_sp.rd_file, (unsigned long)s_sp.wr_file);
}

/* Ghi 1 ban ghi vao cuoi SD. Goi khi giu s_lock. */
static bool spool_append(const rec_hdr_t *rh, const void *data)
{
    if (!sd_card_lock(1000))
        return false;
    bool ok = false;
    if (sd_card_is_mounted())
    {
        if (!s_sp_scanned)
            spool_scan(true);
        if (s_sp_scanned)
        {
            char p[64];
            seg_path(s_sp.wr_file, p, sizeof(p));
            FILE *f = fopen(p, "ab");
            if (f)
            {
                ok = fwrite(rh, 1, sizeof(*rh), f) == sizeof(*rh) && fwrite(data, 1, rh->len, f) == rh->len;
                if (fclose(f) != 0)
                    ok = false;
            }
            if (ok)
            {
                s_wr_size += sizeof(*rh) + rh->len;
                s_sd_bytes += sizeof(*rh) + rh->len;
                if (s_wr_size >= SEG_MAX_BYTES)
                {
                    s_sp.wr_file++;
                    s_wr_size = 0;
                    sp_save();
                }
            }
            else
            {
                sd_card_report_error();
                s_sp_scanned = false;
            }
        }
    }
    sd_card_unlock();
    return ok;
}

/* ================= hang doi FRAM ================= */

static bool fram_fits(size_t need)
{
    return s_hdr.used + need <= DATA_SIZE;
}

static esp_err_t fram_append(const rec_hdr_t *rh, const void *data)
{
    esp_err_t err = ring_wr(s_hdr.head, rh, sizeof(*rh));
    if (err == ESP_OK)
        err = ring_wr(s_hdr.head + sizeof(*rh), data, rh->len);
    if (err != ESP_OK)
        return err;
    uint32_t n = sizeof(*rh) + rh->len;
    s_hdr.head = (s_hdr.head + n) % DATA_SIZE;
    s_hdr.used += n;
    s_hdr.count++;
    hdr_save(); /* ban ghi da nam tron trong FRAM roi moi cap nhat con tro */
    return ESP_OK;
}

/* Doc header ban ghi cu nhat + kiem tra. false = hong -> xoa sach FRAM */
static bool fram_oldest_hdr(rec_hdr_t *rh)
{
    if (s_hdr.count == 0)
        return false;
    if (ring_rd(s_hdr.tail, rh, sizeof(*rh)) != ESP_OK)
        return false;
    if (rh->magic != REC_MAGIC || rh->len == 0 || rh->len > s_max_rec || sizeof(*rh) + rh->len > s_hdr.used)
    {
        ESP_LOGE(TAG, "ban ghi FRAM hong (magic=%04X len=%u) -> xoa hang doi FRAM (%lu ban ghi)", rh->magic,
                 rh->len, (unsigned long)s_hdr.count);
        s_dropped += s_hdr.count;
        hdr_reset();
        return false;
    }
    return true;
}

static void fram_drop_oldest(void)
{
    rec_hdr_t rh;
    if (!fram_oldest_hdr(&rh))
        return;
    uint32_t n = sizeof(rh) + rh.len;
    s_hdr.tail = (s_hdr.tail + n) % DATA_SIZE;
    s_hdr.used -= n;
    s_hdr.count--;
    if (s_hdr.count == 0)
        s_hdr.used = 0, s_hdr.tail = s_hdr.head;
    hdr_save();
}

/* ================= nap SD -> FRAM ================= */

static void refill(void)
{
    if (!spool_pending() || s_hdr.used >= REFILL_BELOW)
        return;
    if (!sd_card_lock(1000))
        return;
    if (!sd_card_is_mounted())
    {
        sd_card_unlock();
        return;
    }
    if (!s_sp_scanned)
        spool_scan(true);

    bool changed = false;
    int moved = 0;
    FILE *f = NULL;
    uint32_t open_no = 0;
    char p[64];

    while (moved < REFILL_BATCH && spool_pending())
    {
        if (!f || open_no != s_sp.rd_file)
        {
            if (f)
                fclose(f);
            seg_path(s_sp.rd_file, p, sizeof(p));
            f = fopen(p, "rb");
            open_no = s_sp.rd_file;
            if (!f)
            {
                if (s_sp.rd_file < s_sp.wr_file)
                {
                    ESP_LOGW(TAG, "mat file %s (the khac?) -> bo qua", p);
                    s_sp.rd_file++;
                    s_sp.rd_off = 0;
                    changed = true;
                    continue;
                }
                s_wr_size = 0; /* file ghi chua tao */
                s_sp.rd_off = 0;
                break;
            }
            if (fseek(f, s_sp.rd_off, SEEK_SET) != 0)
            {
                sd_card_report_error();
                break;
            }
        }

        rec_hdr_t rh;
        size_t r = fread(&rh, 1, sizeof(rh), f);
        if (r == 0 && feof(f))
        {
            /* het file */
            if (s_sp.rd_file < s_sp.wr_file)
            {
                fclose(f);
                f = NULL;
                seg_path(s_sp.rd_file, p, sizeof(p));
                unlink(p);
                s_sp.rd_file++;
                s_sp.rd_off = 0;
                changed = true;
                continue;
            }
            break; /* da doc kip file dang ghi */
        }

        bool bad = (r != sizeof(rh) || rh.magic != REC_MAGIC || rh.len == 0 || rh.len > s_max_rec);
        if (!bad && fread(s_tmp, 1, rh.len, f) != rh.len)
            bad = true;
        if (!bad && crc_of(s_tmp, rh.len) != rh.crc)
            bad = true;
        if (bad)
        {
            ESP_LOGE(TAG, "du lieu SD hong o file %lu offset %lu -> bo phan con lai cua file",
                     (unsigned long)s_sp.rd_file, (unsigned long)s_sp.rd_off);
            s_dropped++;
            fclose(f);
            f = NULL;
            if (s_sp.rd_file < s_sp.wr_file)
            {
                seg_path(s_sp.rd_file, p, sizeof(p));
                unlink(p);
                s_sp.rd_file++;
                s_sp.rd_off = 0;
            }
            else
            {
                s_sp.wr_file++; /* bo file ghi hien tai, ghi tiep sang file moi */
                s_sp.rd_file = s_sp.wr_file;
                s_sp.rd_off = 0;
                s_wr_size = 0;
            }
            changed = true;
            continue;
        }

        if (!fram_fits(sizeof(rh) + rh.len))
            break;
        if (fram_append(&rh, s_tmp) != ESP_OK)
            break;
        s_sp.rd_off += sizeof(rh) + rh.len;
        s_sd_bytes = s_sd_bytes > sizeof(rh) + rh.len ? s_sd_bytes - (sizeof(rh) + rh.len) : 0;
        changed = true;
        moved++;
    }
    if (f)
        fclose(f);

    /* doc het ca file dang ghi -> xoa no, bat dau file moi (giu SD sach) */
    if (s_sp.rd_file == s_sp.wr_file && s_wr_size > 0 && s_sp.rd_off >= s_wr_size)
    {
        seg_path(s_sp.rd_file, p, sizeof(p));
        unlink(p);
        s_sp.wr_file++;
        s_sp.rd_file = s_sp.wr_file;
        s_sp.rd_off = 0;
        s_wr_size = 0;
        s_sd_bytes = 0;
        changed = true;
        ESP_LOGI(TAG, "da nap het du lieu tu SD ve FRAM");
    }
    if (changed)
        sp_save();
    sd_card_unlock();
    if (moved)
        ESP_LOGI(TAG, "nap %d ban ghi SD -> FRAM (FRAM %lu ban ghi)", moved, (unsigned long)s_hdr.count);
}

/* Gioi han dung luong SD: vuot max_sd_mb hoac the gan day -> xoa doan cu nhat */
static void enforce_cap(void)
{
    if (!sd_card_lock(1000))
        return;
    if (sd_card_is_mounted() && s_sp_scanned)
    {
        for (int i = 0; i < 100 && s_sp.rd_file < s_sp.wr_file; i++)
        {
            uint64_t total = 0, free_b = 0;
            bool low = sd_card_get_space(&total, &free_b) && free_b < SD_MIN_FREE_BYTES;
            bool over = s_sd_bytes > (uint64_t)s_max_sd_mb * 1024 * 1024;
            if (!low && !over)
                break;
            char p[64];
            struct stat st;
            seg_path(s_sp.rd_file, p, sizeof(p));
            uint64_t sz = (stat(p, &st) == 0) ? (uint64_t)st.st_size : 0;
            unlink(p);
            uint64_t lost = sz > s_sp.rd_off ? sz - s_sp.rd_off : 0;
            s_sd_bytes = s_sd_bytes > lost ? s_sd_bytes - lost : 0;
            ESP_LOGW(TAG, "SD %s -> xoa doan cu nhat %s (%llu KB du lieu chua gui)", low ? "gan day" : "vuot gioi han", p,
                     (unsigned long long)(lost >> 10));
            s_dropped++; /* dem theo doan */
            s_sp.rd_file++;
            s_sp.rd_off = 0;
            sp_save();
        }
    }
    sd_card_unlock();
}

static void dq_task(void *arg)
{
    TickType_t last_cap = 0;
    bool was_mounted = false;
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(TASK_PERIOD_MS));
        bool m = sd_card_is_mounted();
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (m && !was_mounted)
            s_sp_scanned = false; /* the vua cam lai: quet lai */
        was_mounted = m;
        refill();
        if (xTaskGetTickCount() - last_cap >= pdMS_TO_TICKS(CAP_CHECK_MS))
        {
            enforce_cap();
            last_cap = xTaskGetTickCount();
        }
        xSemaphoreGive(s_lock);
    }
}

/* ================= API ================= */

esp_err_t data_queue_init(const data_queue_config_t *cfg)
{
    if (s_lock)
        return ESP_OK;
    if (cfg && cfg->max_record)
        s_max_rec = cfg->max_record;
    if (cfg && cfg->max_sd_mb)
        s_max_sd_mb = cfg->max_sd_mb;
    if (cfg && cfg->sd_dir)
        strlcpy(s_dir, cfg->sd_dir, sizeof(s_dir));
    else
        snprintf(s_dir, sizeof(s_dir), "%s/QUEUE", sd_card_mount_point());

    s_tmp = malloc(s_max_rec);
    s_lock = xSemaphoreCreateMutex();
    if (!s_tmp || !s_lock)
        return ESP_ERR_NO_MEM;

    s_fram_ok = fram_is_present();
    if (!s_fram_ok)
    {
        s_ram = heap_caps_calloc(1, FRAM_SIZE_BYTES, MALLOC_CAP_SPIRAM);
        if (!s_ram)
            s_ram = calloc(1, FRAM_SIZE_BYTES);
        if (!s_ram)
            return ESP_ERR_NO_MEM;
        ESP_LOGE(TAG, "KHONG CO FRAM -> hang doi tam trong RAM (mat khi mat dien), van tran sang SD");
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    hdr_load();
    bool sp_ok = sp_load();
    if (sd_card_lock(2000))
    {
        if (sd_card_is_mounted())
            spool_scan(sp_ok);
        sd_card_unlock();
    }
    xSemaphoreGive(s_lock);

    if (xTaskCreatePinnedToCore(dq_task, "data_queue", 4096, NULL, 2, &s_task, 1) != pdPASS)
        return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "san sang: FRAM %lu ban ghi, SD %s", (unsigned long)s_hdr.count,
             spool_pending() ? "con du lieu" : "rong");
    return ESP_OK;
}

esp_err_t data_queue_push(const void *data, size_t len)
{
    if (!s_lock)
        return ESP_ERR_INVALID_STATE;
    if (!data || len == 0 || len > s_max_rec)
        return ESP_ERR_INVALID_SIZE;

    rec_hdr_t rh = {.magic = REC_MAGIC, .len = (uint16_t)len, .crc = crc_of(data, len)};
    size_t need = sizeof(rh) + len;
    esp_err_t err = ESP_OK;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_pushed++;
    bool sd_has = spool_pending();
    if (!sd_has && fram_fits(need))
    {
        err = fram_append(&rh, data);
        s_spill_logged = false;
    }
    else if (spool_append(&rh, data))
    {
        if (!sd_has && !s_spill_logged)
        {
            ESP_LOGW(TAG, "FRAM day (%lu ban ghi) -> luu tiep vao the SD", (unsigned long)s_hdr.count);
            s_spill_logged = true;
        }
    }
    else
    {
        /* khong ghi duoc SD: bo ban ghi cu nhat trong FRAM de giu ban ghi moi */
        int dropped = 0;
        while (!fram_fits(need) && s_hdr.count > 0)
        {
            fram_drop_oldest();
            dropped++;
        }
        if (dropped)
        {
            s_dropped += dropped;
            ESP_LOGW(TAG, "FRAM day, khong co the SD -> bo %d ban ghi cu nhat (tong da bo %lu)", dropped,
                     (unsigned long)s_dropped);
        }
        err = fram_append(&rh, data);
    }
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t data_queue_peek(void *buf, size_t buf_size, size_t *out_len)
{
    if (!s_lock)
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    rec_hdr_t rh;
    if (!fram_oldest_hdr(&rh))
    {
        err = ESP_ERR_NOT_FOUND;
    }
    else if (out_len)
    {
        *out_len = rh.len;
    }
    if (err == ESP_ERR_NOT_FOUND)
    {
        /* rong */
    }
    else if (!buf || buf_size < rh.len)
    {
        err = ESP_ERR_INVALID_SIZE;
    }
    else
    {
        err = ring_rd(s_hdr.tail + sizeof(rh), buf, rh.len);
        if (err == ESP_OK && crc_of(buf, rh.len) != rh.crc)
        {
            ESP_LOGE(TAG, "CRC ban ghi cu nhat sai -> bo ban ghi do");
            fram_drop_oldest();
            s_dropped++;
            err = ESP_ERR_INVALID_CRC;
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t data_queue_pop(void)
{
    if (!s_lock)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = s_hdr.count ? ESP_OK : ESP_ERR_NOT_FOUND;
    if (s_hdr.count)
        fram_drop_oldest();
    bool want_refill = spool_pending() && s_hdr.used < REFILL_BELOW;
    xSemaphoreGive(s_lock);
    if (want_refill && s_task)
        xTaskNotifyGive(s_task);
    return err;
}

uint32_t data_queue_count(void)
{
    return s_hdr.count;
}

bool data_queue_is_empty(void)
{
    return s_hdr.count == 0 && !spool_pending();
}

void data_queue_get_stats(data_queue_stats_t *out)
{
    if (!out || !s_lock)
        return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    out->fram_ok = s_fram_ok;
    out->fram_count = s_hdr.count;
    out->fram_used = s_hdr.used;
    out->fram_capacity = DATA_SIZE;
    out->sd_pending = spool_pending();
    out->sd_bytes = s_sd_bytes;
    out->sd_first_file = s_sp.rd_file;
    out->sd_last_file = s_sp.wr_file;
    out->dropped = s_dropped;
    out->pushed = s_pushed;
    xSemaphoreGive(s_lock);
}

void data_queue_clear(void)
{
    if (!s_lock)
        return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    hdr_reset();
    if (sd_card_lock(5000))
    {
        if (sd_card_is_mounted())
        {
            DIR *d = opendir(s_dir);
            if (d)
            {
                struct dirent *e;
                while ((e = readdir(d)) != NULL)
                {
                    uint32_t n;
                    if (!is_seg_name(e->d_name, &n))
                        continue;
                    char p[64];
                    snprintf(p, sizeof(p), "%s/%.12s", s_dir, e->d_name);
                    unlink(p);
                }
                closedir(d);
            }
        }
        s_sp.wr_file++;
        s_sp.rd_file = s_sp.wr_file;
        s_sp.rd_off = 0;
        s_wr_size = 0;
        s_sd_bytes = 0;
        sp_save();
        sd_card_unlock();
    }
    xSemaphoreGive(s_lock);
    ESP_LOGW(TAG, "da xoa sach hang doi");
}
