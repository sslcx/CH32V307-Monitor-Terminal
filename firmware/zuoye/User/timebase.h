/********************************** (C) COPYRIGHT *******************************
* File Name          : timebase.h
* Description        : 1 ms 系统时基（TIM3），供采样调度与时间戳使用（自研）
*********************************************************************************/
#ifndef __TIMEBASE_H
#define __TIMEBASE_H

#include "app_config.h"

void     timebase_init(void);
uint32_t timebase_ms(void);

#endif /* __TIMEBASE_H */
