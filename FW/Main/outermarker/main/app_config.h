#ifndef __APP_CONFIG_H__
#define __APP_CONFIG_H__

/*
 * Mach do Outer Marker - Noi Bai (MCU.SchDoc): ESP32-S3-WROOM-1 N16R8.
 * Chi giam sat 2 LED cua 2 may phat (Analog_1, Analog_2), bao ve gateway qua RS485.
 */

#include "driver/gpio.h"
#include "driver/uart.h"

#define APP_FW_VERSION_MAJOR 1
#define APP_FW_VERSION_MINOR 0
#define APP_FW_VERSION_PATCH 0
#define APP_FW_VERSION "1.0.0"
#define APP_HW_VERSION "OM_MCU_V1"

/* ================= RS485 toi gateway (TD501M485, tu dao chieu) ================= */
#define RS485_UART_NUM UART_NUM_1
#define RS485_RX_GPIO GPIO_NUM_16 /* UART_RXD_485 -> R6 -> IC1 RXD */
#define RS485_TX_GPIO GPIO_NUM_17 /* UART_TXD_485 -> R7 -> IC1 TXD */
#define RS485_BAUD 57600           /* phai giong RS485_BAUD cua gateway */
/* Khong nhan duoc lenh hoi hop le trong chung nay ms -> coi nhu mat ket noi gateway */
#define GW_LINK_TIMEOUT_MS 3000

/* ---- Analog_1 (JP1, IO4): cam bien quang LED may phat I ---- */
#define OM_A1_GPIO GPIO_NUM_4
#define OM_A1_ON_MV 800
#define OM_A1_OFF_MV 1200
#define OM_A1_ON_IS_HIGH 0 /* LED sang -> dien ap giam */

/* ---- Analog_2 (JP3, IO5): cam bien quang LED may phat II ---- */
#define OM_A2_GPIO GPIO_NUM_5
#define OM_A2_ON_MV 800
#define OM_A2_OFF_MV 1200
#define OM_A2_ON_IS_HIGH 0

/* ---- Analog_3 (JP4, IO3): cam bien Hall cong tac СЕТЬ I ---- */
#define OM_A3_GPIO GPIO_NUM_3
#define OM_A3_ON_MV 800   /* TODO: dat theo dien ap do thuc te */
#define OM_A3_OFF_MV 1200
#define OM_A3_ON_IS_HIGH 0

/* ---- Analog_4 (JP5, IO9): cam bien Hall cong tac СЕТЬ II ---- */
#define OM_A4_GPIO GPIO_NUM_9
#define OM_A4_ON_MV 800   /* TODO: dat theo dien ap do thuc te */
#define OM_A4_OFF_MV 1200
#define OM_A4_ON_IS_HIGH 0

/* LED bao co the nhap nhay theo ma Morse: giu trang thai "sang" them chung nay ms sau lan sang cuoi */
#define OM_LED_HOLD_MS 30
/* Cong tac: trang thai moi phai on dinh chung nay ms moi nhan */
#define OM_SW_DEBOUNCE_MS 30

/* Kiem tra chieu nguong luc build */
#define OM_CHECK_THRESH(n)                                                                                   \
    _Static_assert(OM_##n##_ON_IS_HIGH ? (OM_##n##_ON_MV > OM_##n##_OFF_MV) : (OM_##n##_ON_MV < OM_##n##_OFF_MV), \
                   "OM_" #n ": ON_IS_HIGH = 1 can ON_MV > OFF_MV, = 0 can ON_MV < OFF_MV")
OM_CHECK_THRESH(A1);
OM_CHECK_THRESH(A2);
OM_CHECK_THRESH(A3);
OM_CHECK_THRESH(A4);

#define OM_SAMPLE_PERIOD_MS 10 /* doc ADC moi 10 ms, moi lan trung binh 4 mau */

/* ================= LED tren mach (anode -> 330R -> +3.3V, cathode -> IO: sang khi IO = 0) ================= */
#define LED_AP_GPIO GPIO_NUM_21     /* D12: AP nap firmware dang phat */
#define LED_GW_GPIO GPIO_NUM_47     /* D10: dang ket noi voi gateway */
#define LED_SIGNAL_GPIO GPIO_NUM_48 /* D9 : co it nhat 1 LED may phat dang sang */
#define LED_ACTIVE_LEVEL 0
/* Moi LED: thoi gian dao trang thai ngau nhien trong khoang [min, max] ms (50..300) */
#define LED_AP_MIN_MS 180
#define LED_AP_MAX_MS 300
#define LED_GW_MIN_MS 50
#define LED_GW_MAX_MS 150
#define LED_SIGNAL_MIN_MS 100
#define LED_SIGNAL_MAX_MS 220

/* ================= AP cap nhat firmware ================= */
#define UPDATE_FW_AP_SSID_PREFIX "OM-NOIBAI-"   /* + 4 ky tu cuoi MAC */
#define UPDATE_FW_AP_PASSWORD "noibai@2026"     /* >= 8 ky tu, WPA2 */
#define UPDATE_FW_ADMIN_PASSWORD "admin@noibai" /* mat khau trang web nap FW */
#define UPDATE_FW_AP_CHANNEL 11                 /* khac kenh AP cua gateway (6) */
/* 0 = AP bat lien tuc. >0 = tu tat AP sau chung nay phut neu khong co ai ket noi */
#define UPDATE_FW_AP_AUTO_OFF_MIN 0
#define BUZZER_GPIO GPIO_NUM_15
#endif