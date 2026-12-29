#ifndef __DATA_QUEUE_H__
#define __DATA_QUEUE_H__

/*
 * Hang doi ban tin cho gui len server, khong mat khi mat dien.
 *
 *   push() ──► [FRAM 32 KB, vong tron] ──► peek()/pop()  (cloud_manager gui xong moi pop)
 *                    ▲
 *      FRAM day ──► [the SD: <mount>/QUEUE/Q0000001.BIN ...] ──(FRAM con < 50%: chuyen nguoc ve FRAM)
 *
 *   - Ban ghi binh thuong vao FRAM. FRAM day -> ghi tiep vao the SD (file 256 KB / doan).
 *     Khi tren SD con ban ghi, moi ban ghi moi deu vao SD de giu dung thu tu cu -> moi.
 *   - Task nen: FRAM rong duoi 50% va SD con du lieu -> doc tu SD nap lai vao FRAM theo thu tu.
 *     Nguoi doc (cloud_manager) chi can peek/pop tren FRAM.
 *   - Khong co the / the loi ma FRAM day -> bo ban ghi CU NHAT trong FRAM (giu du lieu moi), dem so bo.
 *     (Khi the bi rut luc SD con du lieu: ban ghi moi vao FRAM -> thu tu co the dao, moi ban ghi
 *      nen tu mang thoi gian cua no.)
 *   - SD vuot max_sd_mb hoac the con < 50 MB -> xoa doan SD cu nhat.
 *   - Con tro hang doi + con tro SD luu trong FRAM (2 ban sao, co so thu tu + CRC) -> mat dien giua chung
 *     khong hong hang doi. Mat dien dung luc chuyen SD -> FRAM co the lap 1 so ban ghi (it nhat 1 lan).
 *   - Khong thay FRAM -> dung RAM (PSRAM) thay the (mat khi mat dien), van tran sang SD nhu tren.
 */

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* Vung FRAM 0x00C0..0x00FF de trong cho ung dung (vd dem so lan khoi dong) */
#define DATA_QUEUE_FRAM_APP_ADDR 0x00C0
#define DATA_QUEUE_FRAM_APP_SIZE 64

    typedef struct
    {
        const char *sd_dir;  /* NULL = "<mount>/QUEUE" */
        uint32_t max_sd_mb;  /* 0 = 1024 */
        uint16_t max_record; /* 0 = 1024 byte */
    } data_queue_config_t;

    typedef struct
    {
        bool fram_ok;            /* false = dang dung RAM thay FRAM */
        uint32_t fram_count;     /* so ban ghi trong FRAM */
        uint32_t fram_used;      /* byte da dung trong vung du lieu FRAM */
        uint32_t fram_capacity;  /* byte vung du lieu FRAM */
        bool sd_pending;         /* tren SD con ban ghi chua nap ve */
        uint64_t sd_bytes;       /* byte du lieu tren SD chua nap ve (uoc tinh) */
        uint32_t sd_first_file;  /* so file doc */
        uint32_t sd_last_file;   /* so file ghi */
        uint32_t dropped;        /* so ban ghi da bo (tu luc khoi dong) */
        uint32_t pushed;         /* tong so push (tu luc khoi dong) */
    } data_queue_stats_t;

    /* Goi sau fram_init() va sd_card_init() (fram / the loi van chay duoc) */
    esp_err_t data_queue_init(const data_queue_config_t *cfg);

    /* Them 1 ban ghi (1..max_record byte). ESP_OK ke ca khi phai bo ban ghi cu de co cho. */
    esp_err_t data_queue_push(const void *data, size_t len);

    /* Doc ban ghi cu nhat ma KHONG xoa. ESP_ERR_NOT_FOUND = rong, ESP_ERR_INVALID_SIZE = buf nho
     * (out_len = kich thuoc can). */
    esp_err_t data_queue_peek(void *buf, size_t buf_size, size_t *out_len);

    /* Xoa ban ghi cu nhat (goi sau khi server xac nhan da nhan) */
    esp_err_t data_queue_pop(void);

    /* Tong so ban ghi trong FRAM (SD tinh rieng qua stats) */
    uint32_t data_queue_count(void);
    bool data_queue_is_empty(void);

    void data_queue_get_stats(data_queue_stats_t *out);

    /* Xoa sach hang doi (FRAM + SD). Dung khi bao tri. */
    void data_queue_clear(void);

#ifdef __cplusplus
}
#endif

#endif
