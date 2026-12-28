/********************************** (C) COPYRIGHT *******************************
* File Name          : alarm.h
* Description        : 告警回差判定、安全状态联动与现场触发链路（自研）
*********************************************************************************/
#ifndef __ALARM_H
#define __ALARM_H

#include "app_config.h"
#include "adc_sampler.h"

/* 触发链路动作（命令 0x30），供 NFR-6 验收现场触发验证 */
#define TRIG_CLEAR       0   /* 清除强制状态，回到正常判定 */
#define TRIG_FORCE_ALARM 1   /* 强制进入告警 */
#define TRIG_FORCE_FAULT 2   /* 强制进入故障/安全状态 */

void     alarm_init(uint8_t src, int16_t high, int16_t low);
void     alarm_set_params(uint8_t src, int16_t high, int16_t low);

/* 每个采样点调用一次，返回当前系统状态 */
uint8_t  alarm_update(const sample_t *s);

/* 现场触发链路：注入/清除告警与故障，返回执行后的状态 */
uint8_t  alarm_trigger(uint8_t action);

uint8_t  alarm_get_state(void);
uint8_t  alarm_get_src(void);
int16_t  alarm_get_high(void);
int16_t  alarm_get_low(void);

#endif /* __ALARM_H */
