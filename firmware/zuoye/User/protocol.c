/********************************** (C) COPYRIGHT *******************************
* File Name          : protocol.c
* Description        : 自定义串口协议的帧编解码与差错检测（自研）
*
* 帧布局（下标相对帧头）：
*   [0]=0xAA [1]=0x55 [2]=CMD [3]=LEN [4]=SEQ
*   [5 .. 5+LEN-1]=PAYLOAD
*   [5+LEN]=CRC_H [6+LEN]=CRC_L [7+LEN]=0x0D
*   总长 = 8 + LEN
*
* 差错检测策略：帧头、帧尾、LEN 越界、CRC 不符一律丢弃，不允许当作正确帧执行。
*********************************************************************************/
#include "protocol.h"

uint16_t proto_crc16(const uint8_t *data, uint16_t n)
{
    uint16_t crc = CRC16_INIT;
    uint16_t i;
    uint8_t  bit;

    for(i = 0; i < n; i++)
    {
        crc ^= (uint16_t)data[i] << 8;
        for(bit = 0; bit < 8; bit++)
        {
            if(crc & 0x8000)
                crc = (uint16_t)((crc << 1) ^ CRC16_POLY);
            else
                crc = (uint16_t)(crc << 1);
        }
    }
    return crc;
}

uint16_t proto_build(uint8_t *out, uint8_t cmd, uint8_t seq,
                     const uint8_t *payload, uint8_t len)
{
    uint16_t crc;
    uint8_t  i;

    if(len > PAYLOAD_MAX) len = PAYLOAD_MAX;

    out[0] = FRAME_HEAD_0;
    out[1] = FRAME_HEAD_1;
    out[2] = cmd;
    out[3] = len;
    out[4] = seq;
    for(i = 0; i < len; i++) out[5 + i] = payload ? payload[i] : 0;

    /* CRC 覆盖 CMD/LEN/SEQ/PAYLOAD，共 3+LEN 字节 */
    crc = proto_crc16(out + 2, (uint16_t)(3 + len));
    out[5 + len] = (uint8_t)(crc >> 8);
    out[6 + len] = (uint8_t)(crc & 0xFF);
    out[7 + len] = FRAME_TAIL;

    return (uint16_t)(FRAME_FIXED_LEN + len);
}

int proto_parse(const uint8_t *buf, uint16_t buf_len,
                proto_frame_t *out, uint8_t *err)
{
    uint16_t need;
    uint16_t crc_recv, crc_calc;
    uint8_t  len, i;

    if(buf_len < 2)
    {
        return 0;
    }
    if(buf[0] != FRAME_HEAD_0 || buf[1] != FRAME_HEAD_1)
    {
        if(err) *err = ERR_FRAME_FORMAT;
        return -1;
    }
    if(buf_len < 4) return 0;

    len = buf[3];
    if(len > PAYLOAD_MAX)
    {
        if(err) *err = ERR_LEN_OVERFLOW;
        return -1;
    }

    need = (uint16_t)(FRAME_FIXED_LEN + len);
    if(buf_len < need) return 0;

    if(buf[need - 1] != FRAME_TAIL)
    {
        if(err) *err = ERR_FRAME_FORMAT;
        return -1;
    }

    crc_recv = (uint16_t)((uint16_t)buf[5 + len] << 8 | buf[6 + len]);
    crc_calc = proto_crc16(buf + 2, (uint16_t)(3 + len));
    if(crc_recv != crc_calc)
    {
        if(err) *err = ERR_CRC;
        return -1;
    }

    out->cmd = buf[2];
    out->len = len;
    out->seq = buf[4];
    for(i = 0; i < len; i++) out->payload[i] = buf[5 + i];

    return 1;
}
