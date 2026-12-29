#pragma once

/*
 * Cau hinh phan cung + tham so ung dung cho mach Gateway_V2 (ESP32-S3-WROOM-1 N16R8).
 * Chan GPIO doc tu schematic Gateway_V2.pdf -- KIEM TRA LAI KHI LAP MACH.
 * (N16R8 dung PSRAM octal -> GPIO35/36/37 KHONG dung duoc.)
 */

#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/i2c_master.h"
#include "driver/spi_common.h"

/* ================= Phien ban ================= */
/* Phien ban firmware: sua PROJECT_VER trong CMakeLists.txt goc (truyen vao day khi build) */
#ifndef APP_FW_VERSION
#define APP_FW_VERSION "1.0.0"
#endif
#define APP_HW_VERSION "Gateway_V2"

/* ================= SIM A7680C (UART + chan RESET qua transistor) ================= */
#define SIM_UART_NUM UART_NUM_1
#define SIM_TX_GPIO GPIO_NUM_48    /* ESP TX -> net RXD_SIM -> Q6 -> chan RXD cua A7680C */
#define SIM_RX_GPIO GPIO_NUM_47    /* ESP RX <- net TXD_SIM <- Q8 <- chan TXD cua A7680C */
#define SIM_RESET_GPIO GPIO_NUM_45 /* muc 1 = keo RESET cua A7680C xuong (qua transistor) */
#define SIM_PWRKEY_GPIO (-1)       /* mach khong noi PWRKEY ra ESP */
#define SIM_APN "v-internet"       /* Viettel. Vinaphone: "m3-world", Mobifone: "m-wap" */

/* ================= FRAM MB85RC256V (32 KB, I2C) =================
 * Chi khoi tao + kiem tra, CHUA dung (giam sat thoi gian thuc, khong luu goi de gui bu) */
#define FRAM_I2C_PORT I2C_NUM_1
#define FRAM_SDA_GPIO GPIO_NUM_8
#define FRAM_SCL_GPIO GPIO_NUM_18
#define FRAM_I2C_ADDR 0x50 /* A2..A0 = 0 */

/* ================= The nho microSD (SPI) =================
 * Chi khoi tao + mount, CHUA dung */
#define SD_SPI_HOST SPI2_HOST
#define SD_CS_GPIO GPIO_NUM_42
#define SD_SCK_GPIO GPIO_NUM_41
#define SD_MOSI_GPIO GPIO_NUM_40
#define SD_MISO_GPIO GPIO_NUM_39
#define SD_CD_GPIO GPIO_NUM_38 /* card detect */
#define SD_CD_ACTIVE_LEVEL 0   /* muc 0 = co the (doi thanh 1 neu mach nguoc) */
#define SD_MOUNT_POINT "/sdcard"

/* ================= RTC PCF8563 (I2C rieng) ================= */
#define RTC_I2C_PORT I2C_NUM_0
#define RTC_SDA_GPIO GPIO_NUM_2
#define RTC_SCL_GPIO GPIO_NUM_1
#define RTC_INT_GPIO GPIO_NUM_15

/* ================= RS485 (mach do SA500 + Outer Marker chung 1 bus) ================= */
#define RS485_UART_NUM UART_NUM_2
#define RS485_TX_GPIO GPIO_NUM_19 /* IO19/IO20 = chan USB D-/D+ cua S3 (USB-JTAG da tat) */
#define RS485_RX_GPIO GPIO_NUM_20
#define RS485_BAUD 57600 /* TODO: xac nhan toc do baud voi mach do (to giao thuc chua ghi) */

/* ================= Mach do SA500 ================= */
/* Chu ky 1 vong hoi TAT CA mach do tren bus: Main 1 -> Main 2 -> Outer Marker.
 * Neu ca vong hoi lau hon chu ky nay (Main tra loi cham / mat ket noi) thi vong sau chay ngay khi xong. */
#define SA500_POLL_PERIOD_MS 500
#define SA500_RESP_TIMEOUT_MS 350     /* Main tra loi trong 100..300 ms */
#define SA500_OFFLINE_AFTER 3         /* mat N lan hoi lien tiep -> bao mat ket noi */
#define SA500_CRC_MODE SA500_CRC_NONE /* chua biet thuat toan CRC: tam khong kiem tra, xem log "CRC khop" */

/* ================= Mach do Outer Marker (dia chi 0xB1, cung bus) ================= */
#define OM_ENABLE 1
#define OM_RESP_TIMEOUT_MS 150 /* OM tra loi < 60 ms o 9600 baud */
#define OM_OFFLINE_AFTER 3

/* ================= LED / coi ================= */
#define LED_R_GPIO GPIO_NUM_4
#define LED_G_GPIO GPIO_NUM_5
#define LED_B_GPIO GPIO_NUM_6
#define BUZZER_GPIO GPIO_NUM_7

/* LED bao ket noi mach do: co ket noi -> nhay, mat ket noi -> tat.
 * Moi lan dao trang thai chon ngau nhien trong [MIN, MAX] ms (50..300) -> 2 LED khong bao gio nhay dong bo. */
#define LED_OM_GPIO GPIO_NUM_21 /* D8 (vang): +3.3V -> R5 -> D8 -> IO21, sang khi IO21 = 0 */
#define LED_OM_ACTIVE_LEVEL 0
#define LED_OM_MIN_MS 150
#define LED_OM_MAX_MS 300

#define LED_SA500_GPIO GPIO_NUM_46 /* D24 (do): IO46 -> R86 -> D24 -> GND, sang khi IO46 = 1 */
#define LED_SA500_ACTIVE_LEVEL 1
#define LED_SA500_MIN_MS 50
#define LED_SA500_MAX_MS 160

/* ================= Server MQTT (topic + goi tin: xem cloud_manager.h) ================= */
/* 1 = chay thu tren broker cong cong HiveMQ (KHONG bao mat: ai cung doc duoc, chi de test)
 * 0 = server that (TLS + user/password) */
#define MQTT_TEST_HIVEMQ 0

#if MQTT_TEST_HIVEMQ
#define MQTT_BROKER_URI "mqtt://broker.hivemq.com:1883"
#define MQTT_USERNAME ""
#define MQTT_PASSWORD ""
#else
#define MQTT_BROKER_URI "mqtt://103.252.0.96:8883" /* TODO: dia chi server that */
#define MQTT_USERNAME "device01"                       /* TODO */
#define MQTT_PASSWORD "Device01_@"                /* TODO */
#endif

/* Topic: <MQTT_TOPIC_ROOT>/<ma gateway 12 hex>/... - phan mem WinForm phai dat cung MQTT_TOPIC_ROOT */
#define MQTT_TOPIC_ROOT "vatm_noibai_nav"
/* Keep-alive MQTT: gateway chet dot ngot -> broker phat LWT {"online":false} sau ~1,5 x gia tri nay
 * (du phong - phan mem bao mat gateway nhanh hon nho nhip tim R/hb) */
#define MQTT_KEEPALIVE_S 15
#define MQTT_REFRESH_S 10 /* gui lai trang thai mach do moi 10 s (ke ca khong doi) */
#define MQTT_STATUS_S 60  /* gui trang thai gateway moi 60 s */
/* Nhip tim R/hb: chi gui khi da MQTT_HEARTBEAT_S giay khong co goi nao khac len broker
 * (dang gui du lieu SA500/OM lien tuc thi khong ton them nhip tim).
 * WinForm khong nhan goi moi trong 5 s (GatewayStaleAfter) -> bao gateway mat ket noi.
 * Giu GatewayStaleAfter >= 2,5 x gia tri nay de mat 1 nhip tren 4G khong bao nham. */
#define MQTT_HEARTBEAT_S 2

/* ================= OTA tu server (lenh + goi tin: xem component/cloud_manager/ota.h) ================= */
/* Khoa HMAC chung voi server / tool gui lenh (tools/ota_send.py). >= 16 ky tu, DOI truoc khi dung that.
 * Tren broker cong cong ai cung gui duoc lenh: chi lenh co chu ky dung khoa nay moi duoc nap. */
#define OTA_HMAC_KEY "doi-khoa-ota-noibai-2026"
/* 1 = cho phep tai firmware qua http:// (chi de test, van kiem tra SHA-256 + chu ky); 0 = chi https:// */
#define OTA_ALLOW_HTTP 1
/* Firmware moi phai ket noi duoc server trong chung nay giay, neu khong -> quay ve ban cu */
#define OTA_VERIFY_TIMEOUT_S 300

/* ================= AP cap nhat firmware ================= */
#define UPDATE_FW_AP_SSID_PREFIX "GW-NOIBAI-" /* + 4 ky tu cuoi MAC */
#define UPDATE_FW_AP_PASSWORD "noibai@2026"    /* >= 8 ky tu, WPA2 */
#define UPDATE_FW_ADMIN_PASSWORD "admin@noibai" /* mat khau trang web de nap FW / xem log */
#define UPDATE_FW_AP_CHANNEL 6
/* 0 = AP bat lien tuc. >0 = tu tat AP sau chung nay phut neu khong co ai ket noi
 * (khoi dong lai mach de bat lai) */
#define UPDATE_FW_AP_AUTO_OFF_MIN 0