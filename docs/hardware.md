# 硬件引脚分配

芯片：CH32V307VCT6。除核心板外不接外部器件，验证依靠板载 LED、串口数据、片内 Flash 与 PC 端工具。

## 引脚表

| 引脚 | 用途 | 依据 |
| --- | --- | --- |
| PA9 / PA10 | USART1 TX / RX，接 USB-TTL，默认 115200 | `SRC/Debug/debug.c` 的 `USART_Printf_Init` 默认 `DEBUG_UART1`；评估板说明书中 WCHISPTool 串口下载管脚也是 PA9(TX)/PA10(RX) |
| PA0 | 状态指示 LED + PWM 输出，复用 TIM2_CH1 / TIM5_CH1 | `EXAM/GPIO/GPIO_Toggle` 与 `EXAM/RT-Thread` 主闪灯例程都用 PA0；数据手册引脚复用表列出 PA0 默认复用 `TIM2_CH1`、`TIM5_CH1` |
| PC3 | 第二颗状态指示 LED（可选） | `EXAM/RT-Thread/rt-thread/User/main.c` 中 `LED0_PIN 18 //PC3` |
| PA13 / PA14 | SWDIO / SWCLK，WCH-Link 调试下载 | 数据手册引脚表 |

评估板说明书只写了「LED 通过 J3/P1 排针连接主控 MCU 的 IO 口进行控制」，具体跳线位置以板子丝印为准。烧录前先跑一次官方 `GPIO_Toggle` 例程（PA0 翻转）确认 LED 跳线是否接在 PA0 上。

## 一颗 LED 还是两颗

- 只接 PA0 也能满足全部要求：FS-5 的 PWM 亮度与 FS-7 的三态指示在同一颗 LED 上叠加编码——正常按目标占空比常亮、告警快闪、故障进入安全状态（熄灭或固定低占空比慢闪）。
- 接上 PC3 后职责更清楚：PA0 专职 PWM 输出，PC3 专职状态指示，验收现场演示三态更直观，推荐这么做。

## 避开的引脚

PA9/PA10 已被串口占用，PA13/PA14 被调试接口占用，不要再分配给 LED 或 PWM。
