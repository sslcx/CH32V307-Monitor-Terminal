# CH32V307VCT6 多通道监测与记录终端

《单片机及应用》期末综合作业 · 小组 31 · 固件 v0.2.0

本仓库为**纯代码仓**，只收录 MounRiver Studio 固件工程；设计报告、设计文档、实测数据与上位机工具另行单独提交。

## 这个工程做什么

在一片 CH32V307VCT6 上跑一款监测记录终端：持续采集片内温度传感器（ADC ch16）和内部基准电压（ADC ch17），按可配置周期做 8 点滑动平均后把带时间戳的记录循环写进片内 Flash；通过自定义串口协议与 PC 交互（周期上报、参数配置、版本/状态查询、历史数据分页导出）；TIM2_CH1(PA0) 输出 1 kHz PWM 驱动板载 LED，目标变化线性软启动；超阈值告警并联动安全输出，ADC 满量程或状态位超时按坏帧自恢复。除核心板外不接任何外部器件。

## 硬件与环境

| 项 | 说明 |
| --- | --- |
| 主控 | CH32V307VCT6 核心板 |
| ADC | ch16 内部温度、ch17 Vrefint；3 次 ×5 ms 转换取均值 + 8 点滑动平均；校准/EOC 等待带超时上限 |
| 通信 | USART1 PA9-TX / PA10-RX，115200-8-N-1；WCH-LinkE CDC 虚拟串口（COM3） |
| 时基 | TIM3，1 ms |
| 输出 | TIM2_CH1(PA0)，1 kHz PWM，占空比 0~1000 千分比，默认 300（30%），软启动 1000 ms |
| 存储 | 片内 Flash：参数双备份页 A/B（0x0800C000 / 0x0800D000）+ 记录 8 页循环（0x08010000 起，1024 条 ×32 B） |
| IDE | MounRiver Studio（MRS），工程文件 `zuoye.wvproj` / `.project`；亦可用自带工具链命令行 `make` |

## 目录结构

```
firmware/zuoye/          ← 总工程本体，MRS 打开此处
├─ User/                 ← 自研源码：main.c、adc_sampler.c、uart_io.c、protocol.c、
│                           timebase.c、pwm_out.c、alarm.c、param_store.c、
│                           record_store.c、app_config.h
├─ Core/ Debug/ Ld/      ← 系统调用、调试支持、链接脚本
├─ Peripheral/           ← 沁恒官方外设驱动库
├─ Startup/              ← 启动汇编
├─ Makefile              ← 命令行构建与烧录脚本
└─ zuoye.wvproj / .project / .cproject / zuoye.launch
```

## 从零构建、烧录、运行

1. 安装 MounRiver Studio（自带 RISC-V 工具链、make 与 OpenOCD），打开 `firmware/zuoye/zuoye.wvproj` 编译。
2. 命令行方式：进入 `firmware/zuoye/`，执行 `make clean && make` 编译，`make flash` 用 WCH-Link 烧录并复位运行（首次若提示读保护，先在 MRS 下载配置里点 Disable Read-Protect）。
3. 打开串口助手选 COM3、115200-8-N-1，**只勾 ASCII / 关闭 HEX 显示**（先确认串口未被其他程序占用）。上电默认只输出纯 ASCII 文本行，每秒一行，例如：

```
T= 6.0C Vref=1252mV period=1000ms seq=14 state=0 PWM=300/300
```

## 串口文本行：一行 6 个字段

| 字段 | 含义 |
| --- | --- |
| `T= 6.0C` | 片内温度传感器结温，0.1 ℃ 精度；空格为正号占位，负值显示 `-`；换算钳位 -40~125 ℃ |
| `Vref=1252mV` | 片内基准电压经 ADC 折算的毫伏值（`raw×3300/4096`），典型 1200~1300 mV，用于监测基准/供电稳定性 |
| `period=1000ms` | 采样上报周期，默认 1000 ms，命令 `0x10` 可改（100~60000 ms） |
| `seq=14` | 单调递增采样序号，每秒 +1；跳号即断链 |
| `state=0` | 系统状态：0 正常 / 1 告警（默认温度 >40.0 ℃）/ 2 故障安全态（PWM 压到 50/1000） |
| `PWM=300/300` | 斜杠前为目标占空比、斜杠后为当前实际输出，0~1000 千分比；300 = 30% |

设备收到任意合法命令帧后会自动并行开启 `0x02` 二进制周期上报；纯文本不含 `0xAA55` 帧头，不干扰协议对齐。复位或重新上电即回到纯文本默认态。

## 串口二进制协议

帧格式：`AA 55 | CMD | LEN | SEQ | PAYLOAD(LEN) | CRC16_H CRC16_L | 0D`，多字节小端；CRC16-CCITT 覆盖 CMD/LEN/SEQ/PAYLOAD（初值 0xFFFF、多项式 0x1021、先发高字节）。

| CMD | 功能 |
| --- | --- |
| `0x01` | 版本查询 |
| `0x02` | 周期数据上报（25 B 载荷：seq、timestamp、temp_raw、vref_raw、temp_0p1c、vref_mv、period、state、差错计数、PWM 目标/实际） |
| `0x10` / `0x11` / `0x12` / `0x13` | 设置周期、通道校准偏移、PWM 输出软启动、告警阈值与回差 |
| `0x14` / `0x15` | 读回全部运行参数 / 读回系统状态 |
| `0x20` / `0x21` | 历史数据分页读取 / 历史数据页导出 |
| `0x30` | 触发告警/故障状态（现场验证链路） |
| `0x0F` / `0xFF` | ACK / NAK（带原命令码与错误码） |

非法帧在解析阶段直接丢弃并回 NAK，不执行命令，也不会误开启二进制上报。
