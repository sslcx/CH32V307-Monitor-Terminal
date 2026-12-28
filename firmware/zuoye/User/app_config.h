/********************************** (C) COPYRIGHT *******************************
* File Name          : app_config.h
* Description        : 应用层全局常量与类型（自研）
*********************************************************************************/
#ifndef __APP_CONFIG_H
#define __APP_CONFIG_H

#include "ch32v30x.h"

/* 固件版本：版本查询命令 0x01 返回此串 */
#define FW_VERSION_STR      "0.2.0"
#define FW_BUILD_DATE       __DATE__
#define FW_BUILD_TIME       __TIME__

/* 串口物理层 */
#define PROTO_BAUD          115200u

/* 协议帧：AA 55 | CMD | LEN | SEQ | PAYLOAD | CRC16_H CRC16_L | 0D
 * PAYLOAD_MAX 扩到 255，使历史记录分页导出一帧可带多条定长记录（见 protocol.md） */
#define FRAME_HEAD_0        0xAA
#define FRAME_HEAD_1        0x55
#define FRAME_TAIL          0x0D
#define PAYLOAD_MAX         255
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

/* PWM：TIM2_CH1(PA0)，1 kHz，占空比用 0~1000 千分比表示 */
#define PWM_DUTY_MAX        1000u
#define PWM_DUTY_DEFAULT     300u
#define PWM_RAMP_DEFAULT_MS  1000u    /* 软启动 0->1000 的默认过渡时间 */
#define PWM_RAMP_MIN_MS      50u
#define PWM_RAMP_MAX_MS      10000u
#define PWM_SAFE_DUTY        50u      /* 故障/告警安全状态占空比 */
#define PWM_ARR              999u     /* 1 kHz，96MHz/96/1000 */
#define PWM_PSC              95u

/* 告警：监测量选择与默认阈值（温度 0.1℃ / 基准 mV） */
#define ALARM_SRC_TEMP      0
#define ALARM_SRC_VREF      1
#define ALARM_DEFAULT_SRC      ALARM_SRC_TEMP
#define ALARM_DEFAULT_HIGH     400      /* 40.0 ℃ */
#define ALARM_DEFAULT_HYST    30       /* 3.0 ℃ 回差 -> 低阈值 370 */

/* 片内 Flash 分区（物理地址 0x0800xxxx；代码区在 0x00000000 起的同名映射）
 * 代码区目前约 11 KB，参数区放在 48 KB 处，记录区从 64 KB 处开始，互不重叠。
 * 页大小 4096（官方 EXAM/FLASH/FLASH_Program 与 flash.h 写保护扇区定义一致）。 */
#define FLASH_PAGE_SIZE      4096u
#define PARAM_MAGIC          0x5041524Du   /* "PARM" */
#define PARAM_PAGE_A         0x0800C000u
#define PARAM_PAGE_B         0x0800D000u
#define RECORD_BASE          0x08010000u
#define RECORD_PAGES         8u
#define RECORD_SIZE          32u          /* 定长记录字节数 */
#define RECORD_PER_PAGE      (FLASH_PAGE_SIZE / RECORD_SIZE)   /* 128 */
#define RECORD_CAPACITY      (RECORD_PAGES * RECORD_PER_PAGE)   /* 1024 */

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
