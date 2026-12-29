/********************************** (C) COPYRIGHT *******************************
* File Name          : adc_sampler.h
* Description        : 两路片内模拟源采集、平滑滤波与周期调度（自研）
*********************************************************************************/
#ifndef __ADC_SAMPLER_H
#define __ADC_SAMPLER_H

#include "app_config.h"

typedef struct
{
    uint32_t seq;           /* 采样序号，单调递增，用于检查断链 */
    uint32_t timestamp_ms;  /* 上电后毫秒时间戳 */
    uint16_t temp_raw;     /* 片内温度传感器（通道16）平滑后原始值 */
    uint16_t vref_raw;      /* 内部基准电压（通道17）平滑后原始值 */
    int16_t  temp_0p1c;     /* 换算温度，单位 0.1 摄氏度 */
    uint16_t vref_mv;       /* 换算电压，单位 mV */
    uint16_t period_ms;     /* 当前采样周期 */
    uint8_t  sys_state;     /* 系统状态：正常/告警/故障 */
} sample_t;

/* ADC 初始化与校准（带状态位超时保护）：0=成功，-1=超时失败，由调用方按自恢复重试 */
int      adc_sampler_init(void);

/* 修改采样周期，立即生效（下一个采样点按新周期排程） */
void     adc_sampler_set_period(uint32_t ms);
uint32_t adc_sampler_get_period(void);
int16_t  adc_sampler_get_cal(void);

/* 用户可设的通道校准偏移（原始码值），由参数区恢复并经命令 0x11 配置 */
void     adc_sampler_set_cal(int16_t temp_off, int16_t vref_off);

/* 主循环轮询：到达采样点返回 1 并填充 out，否则返回 0 */
int      adc_sampler_poll(sample_t *out);

#endif /* __ADC_SAMPLER_H */
