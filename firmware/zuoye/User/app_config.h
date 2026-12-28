/********************************** (C) COPYRIGHT *******************************
* File Name          : app_config.h
* Description        : 应用层全局常量与类型（自研）
*********************************************************************************/
#ifndef __APP_CONFIG_H
#define __APP_CONFIG_H

#include "ch32v30x.h"

/* 固件版本：版本查询命令 0x01 返回此串 */
#define FW_VERSION_STR      "0.1.0"
#define FW_BUILD_DATE       __DATE__
#define FW_BUILD_TIME       __TIME__

/* 串口物理层 */
#define PROTO_BAUD          115200u

/* 协议帧：AA 55 | CMD | LEN | SEQ | PAYLOAD | CRC16_H CRC16_L | 0D */
#define FRAME_HEAD_0        0xAA
#define FRAME_HEAD_1        0x55
#define FRAME_TAIL          0x0D
#define PAYLOAD_MAX         64
#define FRAME_FIXED_LEN     8       /* 头2 + CMD1 + LEN1 + SEQ1 + CRC2 + 尾1 */
#define FRAME_MAX_LEN       (FRAME_FIXED_LEN + PAYLOAD_MAX)

/* CRC16-CCITT：初值 0xFFFF，多项式 0x1021，先发高字节 */
#define CRC16_INIT          0xFFFF
#define CRC16_POLY          0x1021

/* 采样周期（毫秒）：默认 1s，可用命令 0x10 修改并立即生效 */
#define SAMPLE_PERIOD_DEFAULT_MS  1000u
#define SAMPLE_PERIOD_MIN_MS      100u
#define SAMPLE_PERIOD_MAX_MS      60000u

/* 平滑滤波窗口长度（滑动平均） */
#define FILTER_WINDOW        8

/* 系统状态，用于记录与上报 */
typedef enum
{
    SYS_NORMAL = 0,     /* 正常 */
    SYS_ALARM  = 1,     /* 告警 */
    SYS_FAULT  = 2      /* 故障 / 安全状态 */
} sys_state_t;

/* 协议错误码，NAK 的 PAYLOAD 携带 */
typedef enum
{
    ERR_CRC            = 0x01,
    ERR_FRAME_FORMAT   = 0x02,
    ERR_LEN_OVERFLOW   = 0x03,
    ERR_CMD_UNSUPPORTED= 0x04,
    ERR_PARAM_RANGE    = 0x05
} proto_err_t;

#endif /* __APP_CONFIG_H */
