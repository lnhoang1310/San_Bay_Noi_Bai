#ifndef __MESURE_MANAGER_H__
#define __MESURE_MANAGER_H__

/*
 * Do trang thai qua cac kenh ADC (moi kenh 1 tin hieu ON/OFF):
 *   MM_CH_TX1 / MM_CH_TX2   LED may phat I / II        (Analog_1, Analog_2)
 *   MM_CH_NET1 / MM_CH_NET2 cong tac СЕТЬ I / СЕТЬ II  (Analog_3, Analog_4)
 *
 *   - Doc moi sample_period_ms, trung binh 4 mau, doi ra mV (co hieu chinh ADC neu chip co eFuse)
 *   - Moi kenh: muc tich cuc (dien ap thap hay cao = ON), nguong co tre ON/OFF
 *   - debounce_ms: trang thai moi phai giu on dinh chung nay ms moi nhan (cong tac gat)
 *   - hold_ms: sau lan ON cuoi van bao ON them chung nay ms (LED nhay theo ma Morse)
 */

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    enum
    {
        MM_CH_TX1 = 0,
        MM_CH_TX2,
        MM_CH_NET1,
        MM_CH_NET2,
        MM_CH_COUNT
    };

    typedef struct
    {
        const char *name;     /* ten de log */
        int gpio;             /* chan ADC1 */
        bool active_low;      /* true: dien ap thap = ON */
        uint16_t on_mv;       /* nguong vao ON  (active_low: <= on_mv,  nguoc lai: >= on_mv) */
        uint16_t off_mv;      /* nguong vao OFF (active_low: >= off_mv, nguoc lai: <= off_mv) */
        uint32_t debounce_ms; /* 0 = nhan ngay */
        uint32_t hold_ms;     /* 0 = khong giu */
    } mesure_channel_config_t;

    typedef struct
    {
        mesure_channel_config_t ch[MM_CH_COUNT];
        uint32_t sample_period_ms;
    } mesure_manager_config_t;

    typedef struct
    {
        bool ok;           /* kenh doc duoc */
        bool raw_on;       /* trang thai sau nguong co tre + debounce */
        bool on;           /* trang thai bao ve gateway (co giu hold_ms) */
        uint16_t mv;       /* dien ap hien tai */
        uint16_t min_mv;   /* thap nhat / cao nhat trong ~1-2 s gan nhat (moi mau 10 ms, de debug) */
        uint16_t max_mv;
        uint32_t on_count; /* so lan chuyen OFF -> ON */
    } mesure_channel_t;

    typedef void (*mesure_change_cb_t)(int ch, const mesure_channel_t *st, void *ctx);

    esp_err_t mesure_manager_init(const mesure_manager_config_t *cfg);

    /* Goi tu task do moi khi trang thai "on" cua 1 kenh thay doi */
    void mesure_manager_set_cb(mesure_change_cb_t cb, void *ctx);

    bool mesure_manager_get(int ch, mesure_channel_t *out);
    const char *mesure_manager_name(int ch);
    /* Cau hinh dang dung cua kenh (nguong sau khi da kiem tra) */
    bool mesure_manager_get_config(int ch, mesure_channel_config_t *out);

    /* Doi nguong khi dang chay (on_high = nguong cao hon la ON). Sai chieu / ngoai 0..3300 mV -> ESP_ERR_INVALID_ARG */
    esp_err_t mesure_manager_set_threshold(int ch, uint16_t on_mv, uint16_t off_mv, bool on_high);
    /* Kiem tra nguong hop le (khong doi gi). msg: ly do neu sai */
    bool mesure_manager_threshold_valid(uint16_t on_mv, uint16_t off_mv, bool on_high, const char **msg);

#ifdef __cplusplus
}
#endif

#endif