/********************************** (C) COPYRIGHT *******************************
* File Name          : pwm_out.c
* Description        : PWM 输出、线性软启动、安全状态与 LED 三态指示（自研）
*
* 驱动层用官方 TIM/GPIO 库（参考 EXAM/TIM/PWM_Output），软启动斜率计算、
* 三态指示编码与安全状态联动为应用层自研。
*
* 软启动：从设定时刻的当前占空比起，用 ramp_ms 的时间线性过渡到目标，
* 总过渡时间与变化幅度无关，便于 NFR-1「软启动过渡时间与设定一致」现场验证。
*********************************************************************************/
#include "pwm_out.h"
#include "timebase.h"

#define ALARM_BLINK_MS   200u    /* 告警快闪：200 ms 周期 */
#define FAULT_BLINK_MS   1000u   /* 故障慢闪：1 s 周期 */

static uint16_t g_actual;
static uint16_t g_output;
static uint16_t g_target;
static uint16_t g_ramp_ms;
static uint16_t g_start_duty;
static uint32_t g_start_ms;

static void pwm_hw_init(void)
{
    GPIO_InitTypeDef       gpio;
    TIM_TimeBaseInitTypeDef tim;
    TIM_OCInitTypeDef      oc;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    gpio.GPIO_Pin   = GPIO_Pin_0;
    gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    tim.TIM_Period            = PWM_ARR;
    tim.TIM_Prescaler          = PWM_PSC;
    tim.TIM_ClockDivision      = TIM_CKD_DIV1;
    tim.TIM_CounterMode        = TIM_CounterMode_Up;
    tim.TIM_RepetitionCounter  = 0;
    TIM_TimeBaseInit(TIM2, &tim);

    oc.TIM_OCMode       = TIM_OCMode_PWM1;
    oc.TIM_OutputState = TIM_OutputState_Enable;
    oc.TIM_Pulse       = 0;
    oc.TIM_OCPolarity  = TIM_OCPolarity_High;
    TIM_OC1Init(TIM2, &oc);

    TIM_OC1PreloadConfig(TIM2, TIM_OCPreload_Disable);
    TIM_ARRPreloadConfig(TIM2, ENABLE);
    TIM_Cmd(TIM2, ENABLE);
}

static void pwm_set_duty(uint16_t duty)
{
    if(duty > PWM_DUTY_MAX) duty = PWM_DUTY_MAX;
    TIM_SetCompare1(TIM2, (uint16_t)((uint32_t)duty * PWM_ARR / PWM_DUTY_MAX));
}

void pwm_out_init(void)
{
    pwm_hw_init();
    g_actual     = 0;
    g_output     = 0;
    g_target     = 0;
    g_ramp_ms    = PWM_RAMP_DEFAULT_MS;
    g_start_duty = 0;
    g_start_ms   = timebase_ms();
    pwm_set_duty(0);
}

void pwm_out_set_target(uint16_t duty, uint16_t ramp_ms)
{
    if(duty > PWM_DUTY_MAX) duty = PWM_DUTY_MAX;
    if(ramp_ms < PWM_RAMP_MIN_MS) ramp_ms = PWM_RAMP_MIN_MS;
    if(ramp_ms > PWM_RAMP_MAX_MS) ramp_ms = PWM_RAMP_MAX_MS;

    /* 从「当前实际值」起步，连续改目标也不会跳变 */
    g_start_duty = g_actual;
    g_start_ms   = timebase_ms();
    g_target     = duty;
    g_ramp_ms    = ramp_ms;
}

void pwm_out_poll(uint8_t sys_state)
{
    uint32_t now   = timebase_ms();
    uint32_t dt    = now - g_start_ms;
    int32_t  delta = (int32_t)g_target - (int32_t)g_start_duty;
    uint16_t eff;

    /* 线性插值推进软启动；到达后固定为目标值 */
    if(dt >= g_ramp_ms)
        g_actual = g_target;
    else
        g_actual = (uint16_t)((int32_t)g_start_duty + delta * (int32_t)dt / (int32_t)g_ramp_ms);

    eff = g_actual;

    /* FS-5 故障/告警进安全状态 + FS-7 三态可区分（共用 PA0，叠加编码） */
    if(sys_state == SYS_FAULT)
    {
        if((now % FAULT_BLINK_MS) < (FAULT_BLINK_MS / 4))
            eff = PWM_SAFE_DUTY;
        else
            eff = 0;
    }
    else if(sys_state == SYS_ALARM)
    {
        /* 快闪，在软启动亮度与熄灭间切换 */
        eff = ((now % ALARM_BLINK_MS) < (ALARM_BLINK_MS / 2)) ? g_actual : 0;
    }

    g_output = eff;
    pwm_set_duty(eff);
}

uint16_t pwm_out_get_actual(void)  { return g_actual; }
uint16_t pwm_out_get_output(void)  { return g_output; }
uint16_t pwm_out_get_target(void)  { return g_target; }
uint16_t pwm_out_get_ramp_ms(void) { return g_ramp_ms; }
