#ifndef __OM_LINK_PROTOCOL_H__
#define __OM_LINK_PROTOCOL_H__

/*
 * Giao thuc Gateway <-> mach do Outer Marker (OM) tren RS485 dung chung voi SA500.
 * File nay GIONG HET nhau o 2 project:
 *   gateway     : component/mesure_board_manager/mesure_outermarker_protocol.h/.c
 *   outermarker : component/gw_manager/gw_protocol.h/.c
 *
 * Bus: 9600 8N1, gateway la master, chi 1 mach OM, dia chi 0xB1.
 * Giu kieu khung cua SA500 (66..55 / AA 80 ..) nhung them SEQ + CRC16 cho chac chan.
 *
 * ---- Gateway -> OM (7 byte) ----
 *   [0] 0x66  START
 *   [1] 0xB1  dia chi OM
 *   [2] CMD   0x01 = doc trang thai
 *   [3] SEQ   so thu tu (gateway tang dan, bo qua 0x66), OM tra lai dung SEQ nay
 *   [4] CRC_L \ CRC-16/MODBUS cua byte [0..3]
 *   [5] CRC_H /
 *   [6] 0x55  STOP
 *
 * ---- OM -> Gateway (9 byte) ----
 *   [0] 0xAA  START
 *   [1] 0x80  dia chi gateway
 *   [2] 0xB1  dia chi OM
 *   [3] CMD   = CMD cua lenh hoi (CMD | 0x80 neu OM khong hieu lenh, LEN = 0)
 *   [4] SEQ
 *   [5] LEN   = 1
 *   [6] DATA  b0 = LED may phat I       (1 = ON, 0 = OFF)
 *             b1 = LED may phat II      (1 = ON, 0 = OFF)
 *             b2 = cong tac СЕТЬ I  (hop nho)  (1 = ВКЛ., 0 = ОТКЛ.)
 *             b3 = cong tac СЕТЬ II (hop nho)  (1 = ВКЛ., 0 = ОТКЛ.)
 *             b4..b7 = 0
 *   [7] CRC_L \ CRC-16/MODBUS cua byte [0..6]
 *   [8] CRC_H /
 *
 * Ham thuan, khong dung FreeRTOS/UART -> chay thu duoc tren may tinh.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define OMP_REQ_START 0x66
#define OMP_REQ_STOP 0x55
#define OMP_RESP_START 0xAA
#define OMP_GATEWAY_ADDR 0x80
#define OMP_ADDR_OM 0xB1

#define OMP_CMD_STATUS 0x01
#define OMP_CMD_NACK 0x80 /* OR voi CMD */

#define OMP_REQ_LEN 7
#define OMP_RESP_OVERHEAD 8 /* 6 byte dau + 2 byte CRC */
#define OMP_STATUS_LEN 1
#define OMP_RESP_MAX (OMP_RESP_OVERHEAD + 8)

#define OMP_LED_TX1 0x01
#define OMP_LED_TX2 0x02
#define OMP_SW_NET1 0x04
#define OMP_SW_NET2 0x08

    typedef struct
    {
        bool tx1_on; /* LED may phat I */
        bool tx2_on; /* LED may phat II */
        bool net1_on; /* cong tac СЕТЬ I  o ВКЛ. */
        bool net2_on; /* cong tac СЕТЬ II o ВКЛ. */
    } omp_status_t;

    typedef enum
    {
        OMP_OK = 0,
        OMP_NEED_MORE,   /* chua du byte */
        OMP_ERR_FORMAT,  /* sai START/STOP/dia chi/do dai */
        OMP_ERR_CRC,
        OMP_ERR_SEQ,     /* tra loi cua lenh cu */
        OMP_ERR_NACK,    /* OM khong hieu lenh */
    } omp_result_t;

    uint16_t omp_crc16(const uint8_t *p, size_t n);

    /* Gateway: SEQ tiep theo (bo qua 0x66 de khong bao gio tao ra chuoi "66 A1 00 55" cua SA500) */
    uint8_t omp_next_seq(uint8_t seq);

    /* ---- phia gateway ---- */
    size_t omp_build_request(uint8_t cmd, uint8_t seq, uint8_t out[OMP_REQ_LEN]);
    /* Tim tra loi cho (cmd, seq) trong buf. OMP_OK -> *st (neu cmd = STATUS) */
    omp_result_t omp_find_response(const uint8_t *buf, size_t len, uint8_t cmd, uint8_t seq, omp_status_t *st);

    /* ---- phia OM ---- */
    /* Tim lenh hoi gui cho OM trong buf.
     *   OMP_OK        -> *cmd, *seq; *used = so byte da xu ly (bo di)
     *   OMP_NEED_MORE -> *used = so byte rac dau buf co the bo
     */
    omp_result_t omp_find_request(const uint8_t *buf, size_t len, uint8_t *cmd, uint8_t *seq, size_t *used);
    size_t omp_build_status(uint8_t seq, const omp_status_t *st, uint8_t *out, size_t cap);
    size_t omp_build_nack(uint8_t cmd, uint8_t seq, uint8_t *out, size_t cap);

    const char *omp_result_str(omp_result_t r);

#ifdef __cplusplus
}
#endif

#endif