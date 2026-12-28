/********************************** (C) COPYRIGHT *******************************
* File Name          : alarm.c
* Description        : 告警回差判定、安全状态联动与现场触发链路（自研）
*
* 回差（FS-6）：监测量 >= high 进入告警，<= low(=high-hyst) 才恢复正常，
* 中间区间保持原状态，避免临界抖动。故障状态优先级最高，需显式清除。
* 告警/故障状态会经 pwm_out_poll 联动到安全输出，并经 0x02 上报给 PC。
*********************************************************************************/
#include "alarm.h"

static uint8_t g_src;
static int16_t g_high;
static int16_t g_low;
static uint8_t g_state;
static uint8_t g_forced;        /* 0 无强制；1 强告告警；2 强制故障 */

void alarm_init(uint8_t src, int16_t high, int16_t low)
{
    g_src   = src;
    g_high  = high;
    g_low   = low;
    g_state = SYS_NORMAL;
    g_forced = 0;
}

void alarm_set_params(uint8_t src, int16_t high, int16_t low)
{
    g_src = src; g_high = high; g_low = low;
    /* 不清状态：下一个采样点按回差规则判定，落在 (low, high) 区间时保持原状态，
       正是 FS-6「阈值应带回差，避免临界抖动」要求的迟滞行为 */
}

static int16_t monitored_value(const sample_t *s)
{
    return (g_src == ALARM_SRC_VREF) ? (int16_t)s->vref_mv : s->temp_0p1c;
}

uint8_t alarm_update(const sample_t *s)
{
    int16_t v;

    if(g_forced == TRIG_FORCE_FAULT) { g_state = SYS_FAULT; return g_state; }
    if(g_forced == TRIG_FORCE_ALARM) { g_state = SYS_ALARM;  return g_state; }

    v = monitored_value(s);
    if(v >= g_high)
        g_state = SYS_ALARM;
    else if(v <= g_low)
        g_state = SYS_NORMAL;
    /* 其余区间保持，实现回差 */

    return g_state;
}

uint8_t alarm_trigger(uint8_t action)
{
    if(action == TRIG_FORCE_ALARM || action == TRIG_FORCE_FAULT)
    {
        g_forced = action;
        g_state  = (action == TRIG_FORCE_FAULT) ? SYS_FAULT : SYS_ALARM;
    }
    else
    {
        g_forced = 0;
        g_state  = SYS_NORMAL;   /* 清除后从正常态重新按回差判定 */
    }
    return g_state;
}

uint8_t alarm_get_state(void) { return g_state; }
uint8_t alarm_get_src(void)   { return g_src; }
int16_t alarm_get_high(void) { return g_high; }
int16_t alarm_get_low(void)  { return g_low; }
