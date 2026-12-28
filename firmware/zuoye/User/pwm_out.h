/********************************** (C) COPYRIGHT *******************************
* File Name          : pwm_out.h
* Description        : PWM 输出、线性软启动、安全状态与 LED 三态指示（自研）
*
* 硬件：TIM2_CH1(PA0)，板载 LED1 已用跳线接到 PA0（见 docs/hardware.md）。
* 一颗灯兼任控制输出与状态指示：
*   正常 = 按软启动实际占空比常亮；告警 = 快闪；故障 = 安全占空比慢闪。
*********************************************************************************/
#ifndef __PWM_OUT_H
#define __PWM_OUT_H

#include "app_config.h"

void     pwm_out_init(void);

/* 设定输出目标与过渡时间（ms）。从当前实际占空比线性过渡到目标，不跳变 */
void     pwm_out_set_target(uint16_t duty, uint16_t ramp_ms);

/* 主循环轮询：推进软启动并按系统状态叠加三态指示 */
void     pwm_out_poll(uint8_t sys_state);

uint16_t pwm_out_get_actual(void);  /* 软启动推进值（不含三态叠加） */
uint16_t pwm_out_get_output(void);  /* 实际送到 LED 的占空比（含告警/故障叠加） */
uint16_t pwm_out_get_target(void);
uint16_t pwm_out_get_ramp_ms(void);

#endif /* __PWM_OUT_H */
