/* Giao thuc Gateway <-> Outer Marker. Xem mo ta khung trong file .h (giong het o 2 project). */
#include "mesure_outermarker_protocol.h"
#include <string.h>

uint16_t omp_crc16(const uint8_t *p, size_t n)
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

uint8_t omp_next_seq(uint8_t seq)
{
    seq++;
    if (seq == OMP_REQ_START)
        seq++;
    return seq;
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

/* ================= gateway ================= */

size_t omp_build_request(uint8_t cmd, uint8_t seq, uint8_t out[OMP_REQ_LEN])
{
    out[0] = OMP_REQ_START;
    out[1] = OMP_ADDR_OM;
    out[2] = cmd;
    out[3] = seq;
    put16(out + 4, omp_crc16(out, 4));
    out[6] = OMP_REQ_STOP;
    return OMP_REQ_LEN;
}

static void decode_status(const uint8_t *d, omp_status_t *st)
{
    st->tx1_on = (d[0] & OMP_LED_TX1) != 0;
    st->tx2_on = (d[0] & OMP_LED_TX2) != 0;
    st->net1_on = (d[0] & OMP_SW_NET1) != 0;
    st->net2_on = (d[0] & OMP_SW_NET2) != 0;
}

omp_result_t omp_find_response(const uint8_t *buf, size_t len, uint8_t cmd, uint8_t seq, omp_status_t *st)
{
    omp_result_t best = OMP_NEED_MORE;
    for (size_t i = 0; i + 3 <= len; i++)
    {
        if (buf[i] != OMP_RESP_START || buf[i + 1] != OMP_GATEWAY_ADDR || buf[i + 2] != OMP_ADDR_OM)
            continue;
        if (i + 6 > len)
            return best;
        const uint8_t *f = buf + i;
        size_t plen = f[5];
        if (plen > OMP_RESP_MAX - OMP_RESP_OVERHEAD)
        {
            best = OMP_ERR_FORMAT;
            continue;
        }
        size_t flen = OMP_RESP_OVERHEAD + plen;
        if (i + flen > len)
            return best; /* cho them byte */
        if (omp_crc16(f, 6 + plen) != get16(f + 6 + plen))
        {
            best = OMP_ERR_CRC;
            continue;
        }
        if (f[4] != seq)
        {
            best = OMP_ERR_SEQ;
            continue;
        }
        if (f[3] == (cmd | OMP_CMD_NACK))
            return OMP_ERR_NACK;
        if (f[3] != cmd)
        {
            best = OMP_ERR_FORMAT;
            continue;
        }
        if (cmd == OMP_CMD_STATUS)
        {
            if (plen < OMP_STATUS_LEN)
                return OMP_ERR_FORMAT;
            if (st)
                decode_status(f + 6, st);
        }
        return OMP_OK;
    }
    return best;
}

/* ================= OM ================= */

omp_result_t omp_find_request(const uint8_t *buf, size_t len, uint8_t *cmd, uint8_t *seq, size_t *used)
{
    size_t i = 0;
    for (; i < len; i++)
    {
        if (buf[i] != OMP_REQ_START)
            continue;
        if (i + 1 >= len)
            break; /* giu lai 0x66 cuoi, cho byte sau */
        if (buf[i + 1] != OMP_ADDR_OM)
            continue; /* lenh cho SA500 hoac rac */
        if (i + OMP_REQ_LEN > len)
            break;
        const uint8_t *f = buf + i;
        if (f[6] != OMP_REQ_STOP || omp_crc16(f, 4) != get16(f + 4))
            continue;
        *cmd = f[2];
        *seq = f[3];
        *used = i + OMP_REQ_LEN;
        return OMP_OK;
    }
    *used = i; /* bo phan dau khong the la lenh */
    return OMP_NEED_MORE;
}

static size_t finish(uint8_t *out, uint8_t cmd, uint8_t seq, size_t plen)
{
    out[0] = OMP_RESP_START;
    out[1] = OMP_GATEWAY_ADDR;
    out[2] = OMP_ADDR_OM;
    out[3] = cmd;
    out[4] = seq;
    out[5] = (uint8_t)plen;
    put16(out + 6 + plen, omp_crc16(out, 6 + plen));
    return OMP_RESP_OVERHEAD + plen;
}

size_t omp_build_status(uint8_t seq, const omp_status_t *st, uint8_t *out, size_t cap)
{
    if (cap < OMP_RESP_OVERHEAD + OMP_STATUS_LEN)
        return 0;
    out[6] = (uint8_t)((st->tx1_on ? OMP_LED_TX1 : 0) | (st->tx2_on ? OMP_LED_TX2 : 0) |
                       (st->net1_on ? OMP_SW_NET1 : 0) | (st->net2_on ? OMP_SW_NET2 : 0));
    return finish(out, OMP_CMD_STATUS, seq, OMP_STATUS_LEN);
}

size_t omp_build_nack(uint8_t cmd, uint8_t seq, uint8_t *out, size_t cap)
{
    if (cap < OMP_RESP_OVERHEAD)
        return 0;
    return finish(out, (uint8_t)(cmd | OMP_CMD_NACK), seq, 0);
}

const char *omp_result_str(omp_result_t r)
{
    switch (r)
    {
    case OMP_OK: return "OK";
    case OMP_NEED_MORE: return "thieu byte";
    case OMP_ERR_FORMAT: return "sai khung";
    case OMP_ERR_CRC: return "sai CRC";
    case OMP_ERR_SEQ: return "sai SEQ";
    case OMP_ERR_NACK: return "OM khong hieu lenh";
    }
    return "?";
}