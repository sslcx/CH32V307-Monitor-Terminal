# 硬件引脚分配

芯片：CH32V307VCT6。除核心板外不接外部器件，验证依靠板载 LED、串口数据、片内 Flash 与 PC 端工具。

## 引脚表

| 引脚 | 用途 | 依据 |
| --- | --- | --- |
| PA9 / PA10 | USART1 TX / RX，接 WCH-LinkE 的 RX/TX 排针，默认 115200 | `SRC/Debug/debug.c` 的 `USART_Printf_Init` 默认 `DEBUG_UART1`；评估板说明书中 WCHISPTool 串口下载管脚也是 PA9(TX)/PA10(RX)；《WCH-Link 使用说明》1.3 节明确 WCH-Link 自带一路串口，排针 RX/TX 为收发引脚 |
| PA0 | 状态指示 LED + PWM 输出，复用 TIM2_CH1 / TIM5_CH1 | `EXAM/GPIO/GPIO_Toggle` 与 `EXAM/RT-Thread` 主闪灯例程都用 PA0；数据手册引脚复用表列出 PA0 默认复用 `TIM2_CH1`、`TIM5_CH1` |
| PC3 | 第二颗状态指示 LED（暂不接） | `EXAM/RT-Thread/rt-thread/User/main.c` 中 `LED0_PIN 18 //PC3` |
| PA13 / PA14 | SWDIO / SWCLK，WCH-Link 调试下载 | 数据手册引脚表 |

评估板说明书只写了「LED 通过 J3/P1 排针连接主控 MCU 的 IO 口进行控制」，具体跳线位置以板子丝印为准。

## 实际接线（已确认）

**LED1 已连到 PA0。** 后续代码按这个接法写；正式烧录前先跑一次官方 `GPIO_Toggle` 例程（PA0 翻转）验证灯确实受控。

## 一颗 LED 还是两颗

当前决定只用 LED1（PA0），先不接 PC3，改动最小。FS-5 的 PWM 亮度与 FS-7 的三态指示在同一颗 LED 上叠加编码：

- 正常：按设定目标占空比常亮（软启动平滑过渡）
- 告警：快闪
- 故障：进入安全状态，熄灭或固定低占空比慢闪

如果后面觉得三态不好区分，再加一根 PC3 做专职状态灯，PA0 只管 PWM，验收现场演示更直观。

## 避开的引脚

PA9/PA10 已被串口占用，PA13/PA14 被调试接口占用，不要再分配给 LED 或 PWM。
