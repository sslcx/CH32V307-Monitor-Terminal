/********************************** (C) COPYRIGHT *******************************
* File Name          : param_store.h
* Description        : 运行参数掉电保存与复位恢复（自研）
*
* 机制：两页互为备份，每页头部带 magic / 递增序号 / 长度 / CRC16。
* 提交时只擦写「非当前有效」的那一页，旧页始终保留一份完整镜像，
* 因此任意时刻断电或复位，至少有一份参数可用（FS-3、NFR-4）。
*********************************************************************************/
#ifndef __PARAM_STORE_H
#define __PARAM_STORE_H

#include "app_config.h"

/* 参数区有效载荷固定 32 字节，字节序与命令 0x14 读回一致，见 docs/protocol.md */
#define PARAM_PAYLOAD_SIZE   32u

/* 载荷内字段偏移 */
#define P_OFF_PERIOD     0    /* u32 采样周期 ms */
#define P_OFF_CAL_TEMP   4    /* i16 温度通道校准偏移（原始码值） */
#define P_OFF_CAL_VREF   6    /* i16 基准通道校准偏移（原始码值） */
#define P_OFF_TARGET      8    /* u16 PWM 输出目标 0~1000 */
#define P_OFF_RAMP       10   /* u16 软启动过渡时间 ms */
#define P_OFF_ALARM_SRC  12   /* u8  监测量：0 温度 / 1 基准 */
#define P_OFF_ALARM_HIGH 13   /* i16 告警高阈值 */
#define P_OFF_ALARM_LOW  15   /* i16 告警恢复低阈值（回差） */

/* 上电恢复：扫描两页取有效且序号最大者，全无效则写默认参数 */
void    param_store_init(void);

/* 拷贝当前有效参数载荷 */
void    param_store_read(uint8_t dst[PARAM_PAYLOAD_SIZE]);

/* 提交新参数：写另一页、序号+1、回读校验，成功返回 0 */
int     param_store_commit(const uint8_t src[PARAM_PAYLOAD_SIZE]);

/* 诊断信息，供启动横幅与状态查询使用 */
uint32_t param_store_seq(void);
uint8_t  param_store_active_page(void);   /* 0=A, 1=B */
uint32_t param_store_write_count(void);

#endif /* __PARAM_STORE_H */
