/********************************** (C) COPYRIGHT *******************************
* File Name          : record_store.h
* Description        : 带时间戳的数据记录、Flash 循环覆盖与分页读取（自研）
*********************************************************************************/
#ifndef __RECORD_STORE_H
#define __RECORD_STORE_H

#include "app_config.h"
#include "adc_sampler.h"

#define RECORD_MAGIC      0x52454344u   /* "RECD" */

/* 记录内字段偏移（定长 32 字节，见 docs/protocol.md） */
#define R_OFF_SEQ        0    /* u32 记录序号，单调递增 */
#define R_OFF_TS         4    /* u32 时间戳（上电后 ms） */
#define R_OFF_TEMP_RAW   8    /* u16 */
#define R_OFF_VREF_RAW   10   /* u16 */
#define R_OFF_TEMP_0P1C  12   /* i16 */
#define R_OFF_VREF_MV    14   /* u16 */
#define R_OFF_PERIOD     16   /* u16 */
#define R_OFF_TARGET     18   /* u16 PWM 输出目标 */
#define R_OFF_ACTUAL     20   /* u16 PWM 实际占空比 */
#define R_OFF_STATE      22   /* u8 系统状态 */
#define R_OFF_MAGIC      24   /* u32 RECORD_MAGIC */
#define R_OFF_CRC        28   /* u16 CRC16，覆盖 [0..27] */

/* 一帧最多能带几条记录：(PAYLOAD_MAX - 5) / RECORD_SIZE */
#define HIST_MAX_RECORDS  7u

/* 上电扫描 8 页，恢复写位置与序号；擦除/编程状态在复位后自动重建 */
void     record_store_init(void);

/* 追加一条记录，成功返回 0；内部处理页擦除、残片跳过与回读校验 */
int      record_store_append(const sample_t *s, uint16_t target, uint16_t actual);

/*
 * 分页导出：从 start_seq 起取最多 count 条有效记录，按序号升序紧凑写入 out，
 * 每条 RECORD_SIZE 字节。返回实际条数（out 至少 count*RECORD_SIZE）。
 */
uint8_t  record_store_fetch(uint32_t start_seq, uint8_t count, uint8_t *out);

uint32_t record_store_next_seq(void);
uint32_t record_store_count(void);
uint32_t record_store_write_count(void);

#endif /* __RECORD_STORE_H */
