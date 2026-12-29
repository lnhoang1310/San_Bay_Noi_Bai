#ifndef __INDICATOR_H__
#define __INDICATOR_H__

/*
 * LED trang thai: active -> nhay, khong active -> tat.
 * Moi LED dung 1 timer rieng, moi lan dao trang thai chon ngau nhien thoi gian trong [min_ms, max_ms]
 * (gioi han 50..300 ms) -> cac LED khong bao gio nhay dong bo voi nhau.
 * File dung chung cho gateway va mach Outer Marker.
 */

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define INDICATOR_MAX 4

    typedef struct
    {
        const char *name;     /* ten de log */
        int gpio;             /* -1 = khong dung */
        uint8_t active_level; /* muc logic lam LED sang */
        uint16_t min_ms;      /* thoi gian moi lan dao trang thai: ngau nhien trong [min_ms, max_ms] */
        uint16_t max_ms;
    } indicator_led_config_t;

    esp_err_t indicator_init(const indicator_led_config_t *cfg, int count);

    /* true = nhay, false = tat */
    void indicator_set_active(int id, bool active);

#ifdef __cplusplus
}
#endif

#endif