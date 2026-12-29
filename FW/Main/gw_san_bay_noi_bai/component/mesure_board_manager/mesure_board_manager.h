#ifndef __MESURE_BOARD_MANAGER_H__
#define __MESURE_BOARD_MANAGER_H__

/*
 * Quan ly mach do tren 1 bus RS485 duy nhat (IO19/IO20): SA500 va Outer Marker noi chung bus,
 * phan biet bang dia chi. 1 task hoi vong (master) lan luot tung mach, giu trang thai moi nhat.
 * Giam sat thoi gian thuc -> chi giu ban moi nhat, khong xep hang goi cu.
 *
 *   SA500: Main 1 (0xA1, may tren), Main 2 (0xA2, may duoi)
 *   Outer Marker: 1 mach, dia chi 0xB1 (giao thuc mesure_outermarker_protocol.h)
 */

#include "esp_err.h"
#include "driver/uart.h"
#include "mesure_sa500_protocol.h"
#include "mesure_outermarker_protocol.h"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define MBM_SA500_MAIN_COUNT 2

    typedef struct
    {
        uart_port_t uart_num;
        int tx_gpio;
        int rx_gpio;
        int baud;

        /* SA500 */
        uint32_t sa500_poll_period_ms;  /* 0 = 500 */
        uint32_t sa500_resp_timeout_ms; /* 0 = 350 */
        uint8_t sa500_offline_after;    /* 0 = 3 */
        sa500_crc_mode_t sa500_crc;

        /* Outer Marker */
        bool om_enable;
        uint32_t om_resp_timeout_ms; /* 0 = 150 */
        uint8_t om_offline_after;    /* 0 = 3 */
    } mbm_config_t;

    typedef struct
    {
        uint8_t addr;         /* 0xA1 / 0xA2 */
        bool online;          /* co tra loi hop le gan day */
        bool has_data;        /* da tung nhan duoc it nhat 1 khung */
        int64_t last_ok_us;   /* esp_timer_get_time() luc nhan khung cuoi */
        time_t last_ok_time;  /* gio thuc (0 neu chua co gio) */
        uint8_t miss_count;   /* so lan hoi loi lien tiep */
        uint32_t ok_count;
        uint32_t timeout_count; /* khong co byte nao */
        uint32_t bad_count;     /* co du lieu nhung sai khung / CRC */
        sa500_result_t last_error;
        sa500_status_t st;    /* trang thai moi nhat (giu nguyen khi mat ket noi) */
    } mbm_sa500_main_t;

    typedef enum
    {
        MBM_SA500_EVT_DATA_CHANGED = 0, /* khung moi khac khung truoc (bo qua CRC) */
        MBM_SA500_EVT_ONLINE,           /* lan dau / co lai ket noi */
        MBM_SA500_EVT_OFFLINE,          /* mat SA500_OFFLINE_AFTER lan lien tiep */
        MBM_SA500_EVT_POLLED,           /* moi lan hoi thanh cong (ke ca khong doi) */
    } mbm_sa500_event_t;

    /* Goi tu task RS485: xu ly nhanh, khong block (vd copy roi day sang cloud task) */
    typedef void (*mbm_sa500_cb_t)(mbm_sa500_event_t ev, int idx, const mbm_sa500_main_t *m, void *ctx);

    typedef struct
    {
        bool online;
        bool has_data;
        int64_t last_ok_us;
        uint8_t miss_count;
        uint32_t ok_count;
        uint32_t timeout_count;
        uint32_t bad_count;
        omp_result_t last_error;
        omp_status_t st;      /* trang thai moi nhat: 2 LED may phat + 2 cong tac СЕТЬ */
    } mbm_om_t;

    typedef enum
    {
        MBM_OM_EVT_DATA_CHANGED = 0, /* LED may phat I / II hoac cong tac СЕТЬ I / II doi trang thai */
        MBM_OM_EVT_ONLINE,
        MBM_OM_EVT_OFFLINE,
        MBM_OM_EVT_POLLED,
    } mbm_om_event_t;

    typedef void (*mbm_om_cb_t)(mbm_om_event_t ev, const mbm_om_t *m, void *ctx);

    esp_err_t mbm_init(const mbm_config_t *cfg);

    void mbm_set_sa500_cb(mbm_sa500_cb_t cb, void *ctx);

    /* idx 0 = Main 1 (A1), 1 = Main 2 (A2). Copy an toan giua cac task. */
    bool mbm_sa500_get(int idx, mbm_sa500_main_t *out);

    void mbm_set_om_cb(mbm_om_cb_t cb, void *ctx);
    bool mbm_om_get(mbm_om_t *out);

#ifdef __cplusplus
}
#endif

#endif