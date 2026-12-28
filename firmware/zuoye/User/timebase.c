/********************************** (C) COPYRIGHT *******************************
* File Name          : timebase.c
* Description        : 1 ms 系统时基（TIM3），供采样调度与时间戳使用（自研）
*
* APB1 定时器时钟 = SystemCoreClock（96 MHz，PPRE1=DIV2 时定时器时钟×2）。
* 分频后 1 MHz 计数，ARR=999 即 1 ms 一次更新中断。
* 采样调度只比较 g_ms 与 next_ms，不用延时函数，避免命令处理被阻塞，
* 保证 NFR-1 应答时延与 NFR-2 周期精度。
*********************************************************************************/
#include "timebase.h"

static volatile uint32_t g_ms = 0;

void TIM3_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));

void TIM3_IRQHandler(void)
{
    if(TIM_GetITStatus(TIM3, TIM_IT_Update) != RESET)
    {
        TIM_ClearITPendingBit(TIM3, TIM_IT_Update);
        g_ms++;
    }
}

void timebase_init(void)
{
    TIM_TimeBaseInitTypeDef tim;
    NVIC_InitTypeDef        nvic;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

    tim.TIM_Prescaler         = (uint16_t)(SystemCoreClock / 1000000u - 1u);
    tim.TIM_Period            = 1000u - 1u;
    tim.TIM_ClockDivision     = TIM_CKD_DIV1;
    tim.TIM_CounterMode       = TIM_CounterMode_Up;
    tim.TIM_RepetitionCounter = 0;
    TIM_TimeBaseInit(TIM3, &tim);

    TIM_ClearITPendingBit(TIM3, TIM_IT_Update);
    TIM_ITConfig(TIM3, TIM_IT_Update, ENABLE);

    nvic.NVIC_IRQChannel                   = TIM3_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 0;
    nvic.NVIC_IRQChannelSubPriority        = 0;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);

    TIM_Cmd(TIM3, ENABLE);
}

uint32_t timebase_ms(void)
{
    return g_ms;    /* RV32 上 32 位对齐读是原子的 */
}
