#ifndef __MESURE_SA500_PROTOCOL_H__
#define __MESURE_SA500_PROTOCOL_H__

/*
 * Giao thuc Gateway <-> mach do SA500 (theo 2 to quy dinh viet tay).
 *
 * Gateway -> Main (4 byte):   66 | A1/A2 | 00 | 55          (START, ADD MAIN, DATA1, STOP)
 * Main -> Gateway (16 byte):  AA | 80 | A1/A2 | D1..D11 | CRC1 | CRC2
 *   Main tra loi trong 100..300 ms.
 *
 *   D1  dong ho thong so 0-200
 *   D2  LED: b0 PA1, b1 PA2, b2 V(VSWR), b3 P(POWER), b4 N(NO TONE), b5 C(CONT), b6 PWR PRI, b7 SEC
 *   D3  LED: b0..b6 (chua dat ten), b7 RST
 *   D4  dong ho dien ap / dong PA 0-120
 *   D5, D6 = 0x00
 *   D7  cong tac (theo firmware mach Main): b7 SW-PRI, b6 SEC, b5 = 0, b4 RF, b3 PA-READ, b2 BUP, b1 AUX, b0 CARR
 *   D8  cong tac: b7 IDENT, b6 CONT, b5 SW-OFF, b4 REFL, b3 FRWD, b2 READ, b1 SET, b0 AUD
 *   D9  b7 PA OFF, b6 PA1, b5 PA2 (PA SELECT)
 *       b4..b3 cong tac MONITOR 3 vi tri: b4 = 1 -> vi tri tren, b3 = 1 -> vi tri duoi, 00 = giua
 *       b2..b0 = 0
 *   D10 bien tro RF LEVEL 0-100
 *   D11 bien tro MOD 0-100
 *
 * Phan nay chi la ham thuan (khong dung UART / FreeRTOS) -> chay thu duoc tren may tinh.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SA500_REQ_LEN 4
#define SA500_RESP_LEN 16
#define SA500_REQ_START 0x66
#define SA500_REQ_STOP 0x55
#define SA500_RESP_START 0xAA
#define SA500_GATEWAY_ADDR 0x80
#define SA500_ADDR_MAIN1 0xA1 /* may tren */
#define SA500_ADDR_MAIN2 0xA2 /* may duoi */

/* Cong tac MONITOR (D9 b4..b3) */
/* Cong tac MONITOR (D9 b4..b3) = so 0..2 theo firmware mach Main (doc dien ap 1 chan analog) */
#define SA500_MON_RST 0     /* dien ap thap (RST) - hoac khong khop nguong nao */
#define SA500_MON_ENBL 1    /* dien ap giua (ENBL) */
#define SA500_MON_DSBL 2    /* dien ap cao (DSBL) */
#define SA500_MON_INVALID 3 /* khong dung */

    /* Cach kiem tra 2 byte CRC cuoi khung. To quy dinh chua ghi thuat toan (C4 0B chi la vi du). */
    typedef enum
    {
        SA500_CRC_NONE = 0,       /* khong kiem tra */
        SA500_CRC_MODBUS_LO_HI,   /* CRC-16/MODBUS tren byte 0..13, CRC1 = byte thap */
        SA500_CRC_MODBUS_HI_LO,   /* CRC-16/MODBUS, CRC1 = byte cao */
        SA500_CRC_CCITT_HI_LO,    /* CRC-16/CCITT-FALSE (0x1021, init 0xFFFF), CRC1 = byte cao */
        SA500_CRC_XMODEM_HI_LO,   /* CRC-16/XMODEM (0x1021, init 0), CRC1 = byte cao */
        SA500_CRC_SUM16_HI_LO,    /* tong 16 bit cac byte 0..13, CRC1 = byte cao */
    } sa500_crc_mode_t;

    typedef enum
    {
        SA500_OK = 0,
        SA500_ERR_LEN,      /* thieu byte */
        SA500_ERR_START,    /* byte dau khong phai AA */
        SA500_ERR_GW_ADDR,  /* byte 1 khong phai 80 */
        SA500_ERR_ADDR,     /* tra loi sai dia chi Main */
        SA500_ERR_CRC,
        SA500_ERR_EMPTY,    /* Main tra loi 16 byte 0: chua co du lieu tu mach con 0x81 / 0x82 */
    } sa500_result_t;

    typedef struct
    {
        uint8_t addr;                  /* A1 / A2 */
        uint8_t raw[SA500_RESP_LEN];   /* khung goc (gui nguyen len server / WinForm) */
        uint8_t d[12];                 /* d[1]..d[11] = Data1..Data11 (d[0] bo trong) */

        /* ---- gia tri da giai ma ---- */
        uint8_t rf_meter;   /* D1 0-200 */
        uint8_t pa_meter;   /* D4 0-120 */
        uint8_t rf_level;   /* D10 0-100 */
        uint8_t mod;        /* D11 0-100 */

        bool led_pa1, led_pa2, shut_vswr, shut_power, shut_no_tone, shut_cont, pwr_pri, pwr_sec; /* D2 */
        bool monitor_rst;                                                                        /* D3 b7 */
        bool sw_pri, sw_sec, monitor_enable, rf_on, pa_read_voltage, sw_bup, mode_aux, mode_carr;  /* D7 */
        bool mode_ident, mode_cont, meter_off, meter_refl, meter_frwd, meter_read, meter_set, meter_aud; /* D8 */
        bool pa_sel_off, pa_sel_1, pa_sel_2;                                                     /* D9 b7..b5 */
        uint8_t monitor_sw; /* D9 b4..b3: cong tac MONITOR 3 vi tri (SA500_MON_*) */
    } sa500_status_t;

    /* Tao lenh hoi 4 byte. Tra so byte (4) */
    size_t sa500_build_request(uint8_t addr, uint8_t out[SA500_REQ_LEN]);

    /* Tim khung tra loi hop le cua dia chi addr trong buf (bo qua byte rac / tieng vong lenh hoi).
     * Tra SA500_OK va giai ma vao out neu thay. */
    sa500_result_t sa500_find_response(const uint8_t *buf, size_t len, uint8_t addr, sa500_crc_mode_t crc,
                                       sa500_status_t *out);

    /* Kiem tra / giai ma 1 khung 16 byte */
    sa500_result_t sa500_parse_response(const uint8_t frame[SA500_RESP_LEN], uint8_t addr, sa500_crc_mode_t crc,
                                        sa500_status_t *out);

    /* Tinh 2 byte CRC theo kieu crc cho byte 0..13 */
    void sa500_crc_calc(const uint8_t frame[SA500_RESP_LEN], sa500_crc_mode_t crc, uint8_t *crc1, uint8_t *crc2);

    /* Chan doan: liet ke cac kieu CRC trung voi 2 byte cuoi khung (bitmask theo sa500_crc_mode_t) */
    uint32_t sa500_crc_detect(const uint8_t frame[SA500_RESP_LEN]);

    const char *sa500_crc_name(sa500_crc_mode_t crc);
    const char *sa500_result_str(sa500_result_t r);

#ifdef __cplusplus
}
#endif

#endif