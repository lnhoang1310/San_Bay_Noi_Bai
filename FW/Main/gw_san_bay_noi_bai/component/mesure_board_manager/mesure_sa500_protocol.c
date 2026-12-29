#include "mesure_sa500_protocol.h"
#include <string.h>

#define CRC_DATA_LEN (SA500_RESP_LEN - 2) /* byte 0..13 */

size_t sa500_build_request(uint8_t addr, uint8_t out[SA500_REQ_LEN])
{
    out[0] = SA500_REQ_START;
    out[1] = addr;
    out[2] = 0x00;
    out[3] = SA500_REQ_STOP;
    return SA500_REQ_LEN;
}

/* ================= CRC ================= */

static uint16_t crc16_modbus(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xFFFF;
    while (n--)
    {
        crc ^= *p++;
        for (int i = 0; i < 8; i++)
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

static uint16_t crc16_1021(const uint8_t *p, size_t n, uint16_t init)
{
    uint16_t crc = init;
    while (n--)
    {
        crc ^= (uint16_t)(*p++) << 8;
        for (int i = 0; i < 8; i++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

static uint16_t sum16(const uint8_t *p, size_t n)
{
    uint16_t s = 0;
    while (n--)
        s += *p++;
    return s;
}

void sa500_crc_calc(const uint8_t frame[SA500_RESP_LEN], sa500_crc_mode_t crc, uint8_t *crc1, uint8_t *crc2)
{
    uint16_t v = 0;
    bool lo_first = false;
    switch (crc)
    {
    case SA500_CRC_MODBUS_LO_HI:
        v = crc16_modbus(frame, CRC_DATA_LEN);
        lo_first = true;
        break;
    case SA500_CRC_MODBUS_HI_LO:
        v = crc16_modbus(frame, CRC_DATA_LEN);
        break;
    case SA500_CRC_CCITT_HI_LO:
        v = crc16_1021(frame, CRC_DATA_LEN, 0xFFFF);
        break;
    case SA500_CRC_XMODEM_HI_LO:
        v = crc16_1021(frame, CRC_DATA_LEN, 0x0000);
        break;
    case SA500_CRC_SUM16_HI_LO:
        v = sum16(frame, CRC_DATA_LEN);
        break;
    default:
        *crc1 = frame[14];
        *crc2 = frame[15];
        return;
    }
    *crc1 = lo_first ? (uint8_t)v : (uint8_t)(v >> 8);
    *crc2 = lo_first ? (uint8_t)(v >> 8) : (uint8_t)v;
}

uint32_t sa500_crc_detect(const uint8_t frame[SA500_RESP_LEN])
{
    uint32_t mask = 0;
    for (int m = SA500_CRC_MODBUS_LO_HI; m <= SA500_CRC_SUM16_HI_LO; m++)
    {
        uint8_t c1, c2;
        sa500_crc_calc(frame, (sa500_crc_mode_t)m, &c1, &c2);
        if (c1 == frame[14] && c2 == frame[15])
            mask |= 1u << m;
    }
    return mask;
}

const char *sa500_crc_name(sa500_crc_mode_t crc)
{
    switch (crc)
    {
    case SA500_CRC_NONE: return "NONE";
    case SA500_CRC_MODBUS_LO_HI: return "MODBUS (CRC1=lo)";
    case SA500_CRC_MODBUS_HI_LO: return "MODBUS (CRC1=hi)";
    case SA500_CRC_CCITT_HI_LO: return "CCITT-FALSE (CRC1=hi)";
    case SA500_CRC_XMODEM_HI_LO: return "XMODEM (CRC1=hi)";
    case SA500_CRC_SUM16_HI_LO: return "SUM16 (CRC1=hi)";
    }
    return "?";
}

const char *sa500_result_str(sa500_result_t r)
{
    switch (r)
    {
    case SA500_OK: return "OK";
    case SA500_ERR_LEN: return "thieu byte";
    case SA500_ERR_START: return "sai byte dau";
    case SA500_ERR_GW_ADDR: return "sai dia chi gateway";
    case SA500_ERR_ADDR: return "sai dia chi Main";
    case SA500_ERR_CRC: return "sai CRC";
    case SA500_ERR_EMPTY: return "Main tra loi khung rong (16 byte 0) - mach con 0x81/0x82 chua tra loi Main";
    }
    return "?";
}

/* ================= giai ma ================= */

static bool bit(uint8_t b, int i)
{
    return ((b >> i) & 1) != 0;
}

static uint8_t clamp(uint8_t v, uint8_t max)
{
    return v > max ? max : v;
}

sa500_result_t sa500_parse_response(const uint8_t frame[SA500_RESP_LEN], uint8_t addr, sa500_crc_mode_t crc,
                                    sa500_status_t *out)
{
    if (frame[0] != SA500_RESP_START)
        return SA500_ERR_START;
    if (frame[1] != SA500_GATEWAY_ADDR)
        return SA500_ERR_GW_ADDR;
    if (frame[2] != addr)
        return SA500_ERR_ADDR;
    if (crc != SA500_CRC_NONE)
    {
        uint8_t c1, c2;
        sa500_crc_calc(frame, crc, &c1, &c2);
        if (c1 != frame[14] || c2 != frame[15])
            return SA500_ERR_CRC;
    }
    if (!out)
        return SA500_OK;

    memset(out, 0, sizeof(*out));
    out->addr = addr;
    memcpy(out->raw, frame, SA500_RESP_LEN);
    for (int i = 1; i <= 11; i++)
        out->d[i] = frame[2 + i];
    const uint8_t *d = out->d;

    out->rf_meter = clamp(d[1], 200);
    out->pa_meter = clamp(d[4], 120);
    out->rf_level = clamp(d[10], 100);
    out->mod = clamp(d[11], 100);

    out->led_pa1 = bit(d[2], 0);
    out->led_pa2 = bit(d[2], 1);
    out->shut_vswr = bit(d[2], 2);
    out->shut_power = bit(d[2], 3);
    out->shut_no_tone = bit(d[2], 4);
    out->shut_cont = bit(d[2], 5);
    out->pwr_pri = bit(d[2], 6);
    out->pwr_sec = bit(d[2], 7);

    out->monitor_rst = bit(d[3], 7);

    out->sw_pri = bit(d[7], 7);
    out->sw_sec = bit(d[7], 6);
    out->monitor_enable = bit(d[7], 5);
    out->rf_on = bit(d[7], 4);
    out->pa_read_voltage = bit(d[7], 3);
    out->sw_bup = bit(d[7], 2);
    out->mode_aux = bit(d[7], 1);
    out->mode_carr = bit(d[7], 0);

    out->mode_ident = bit(d[8], 7);
    out->mode_cont = bit(d[8], 6);
    out->meter_off = bit(d[8], 5);
    out->meter_refl = bit(d[8], 4);
    out->meter_frwd = bit(d[8], 3);
    out->meter_read = bit(d[8], 2);
    out->meter_set = bit(d[8], 1);
    out->meter_aud = bit(d[8], 0);

    out->pa_sel_off = bit(d[9], 7);
    out->pa_sel_1 = bit(d[9], 6);
    out->pa_sel_2 = bit(d[9], 5);
    out->monitor_sw = (uint8_t)((d[9] >> 3) & 0x03);
    return SA500_OK;
}

sa500_result_t sa500_find_response(const uint8_t *buf, size_t len, uint8_t addr, sa500_crc_mode_t crc,
                                   sa500_status_t *out)
{
    /* Firmware Main: chua nhan duoc du lieu tu mach con thi gui 16 byte 0 */
    if (len >= SA500_RESP_LEN)
    {
        bool zero = true;
        for (size_t i = 0; i < len && zero; i++)
            zero = buf[i] == 0;
        if (zero)
            return SA500_ERR_EMPTY;
    }
    sa500_result_t best = SA500_ERR_LEN;
    for (size_t i = 0; i + SA500_RESP_LEN <= len; i++)
    {
        if (buf[i] != SA500_RESP_START)
            continue;
        sa500_result_t r = sa500_parse_response(buf + i, addr, crc, out);
        if (r == SA500_OK)
            return SA500_OK;
        if (best == SA500_ERR_LEN || r > best)
            best = r; /* bao loi "gan dung" nhat (vd sai CRC thay vi thieu byte) */
    }
    if (best == SA500_ERR_LEN && len > 0)
    {
        /* co du lieu nhung khong co AA nao du dai */
        for (size_t i = 0; i < len; i++)
            if (buf[i] == SA500_RESP_START)
                return SA500_ERR_LEN;
        return len >= SA500_RESP_LEN ? SA500_ERR_START : SA500_ERR_LEN;
    }
    return best;
}