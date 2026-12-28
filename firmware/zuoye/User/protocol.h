/********************************** (C) COPYRIGHT *******************************
* File Name          : protocol.h
* Description        : 自定义串口协议的帧编解码与差错检测（自研）
*********************************************************************************/
#ifndef __PROTOCOL_H
#define __PROTOCOL_H

#include "app_config.h"

/* 命令字（与 docs/protocol.md 保持一致） */
#define CMD_VERSION     0x01    /* PC -> 设备：版本查询 */
#define CMD_REPORT      0x02    /* 设备 -> PC：实时数据上报 */
#define CMD_SET_PERIOD  0x10    /* PC -> 设备：设置采样周期，立即生效 */
#define CMD_SET_CAL     0x11    /* PC -> 设备：设置通道校准参数 */
#define CMD_SET_OUTPUT  0x12    /* PC -> 设备：设置输出目标（PWM 占空比） */
#define CMD_SET_ALARM   0x13    /* PC -> 设备：设置告警阈值与回差 */
#define CMD_GET_PARAM   0x14    /* PC -> 设备：读回当前全部运行参数（验证掉电保存） */
#define CMD_GET_STATUS  0x15    /* PC -> 设备：读回记录计数、参数序号与系统状态 */
#define CMD_READ_HIST   0x20    /* PC -> 设备：历史数据分页读取 */
#define CMD_HIST_PAGE   0x21    /* 设备 -> PC：历史数据页导出 */
#define CMD_TRIGGER     0x30    /* PC -> 设备：触发告警/异常恢复测试链路 */
#define CMD_ACK         0x0F    /* 双向：通用应答 */
#define CMD_NAK         0xFF    /* 设备 -> PC：错误应答 */

typedef struct
{
    uint8_t cmd;
    uint8_t len;
    uint8_t seq;
    uint8_t payload[PAYLOAD_MAX];
} proto_frame_t;

/* CRC16-CCITT，覆盖 CMD/LEN/SEQ/PAYLOAD */
uint16_t proto_crc16(const uint8_t *data, uint16_t n);

/* 组装一帧，out 长度不小于 FRAME_MAX_LEN，返回帧总字节数 */
uint16_t proto_build(uint8_t *out, uint8_t cmd, uint8_t seq,
                     const uint8_t *payload, uint8_t len);

/*
 * 解析一帧。buf 必须已经是从 0xAA 0x55 开始的完整候选帧。
 * 返回  1：解析成功，out 有效
 *       0：数据不足（buf_len < 8+len），调用方需继续收
 *      -1：差错帧，*err 给出错误码，该帧必须丢弃
 */
int proto_parse(const uint8_t *buf, uint16_t buf_len,
                proto_frame_t *out, uint8_t *err);

#endif /* __PROTOCOL_H */
