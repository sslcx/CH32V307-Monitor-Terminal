# CH32V307VCT6 多通道监测与记录终端

《单片机及应用》期末综合作业 · 小组 31

## 这个工程做什么

在一片 CH32V307VCT6 上跑一款监测记录终端：持续采集片内温度传感器和内部基准电压，按可配置周期平滑处理后把带时间戳的记录循环写进片内 Flash；通过自定义串口协议与 PC 交互（实时上报、参数配置、版本查询、历史数据分页导出）；按设定目标用 PWM 驱动板载 LED，目标变化软启动不跳变；超过阈值时告警并联动安全输出，异常可自动恢复。除核心板外不接任何外部器件。

## 硬件与环境

| 项 | 说明 |
| --- | --- |
| 主控 | CH32V307VCT6 核心板 |
| 通信 | USB-TTL 串口转换器，接 USART1（PA9-TX / PA10-RX） |
| 烧录 | WCH-Link（调试接口），备选 WCHISPTool 串口 ISP |
| IDE | MounRiver Studio（MRS），工程文件为 `.wvproj` / `.project` |
| 官方资料 | 沁恒 CH32V307EVT 例程包，作为驱动层参考；来源清单见附录 |

引脚分配见 [docs/hardware.md](docs/hardware.md)，构建与烧录步骤见 [docs/build-and-flash.md](docs/build-and-flash.md)，通信协议见 [docs/protocol.md](docs/protocol.md)，模块划分与设计决策见 [docs/design-outline.md](docs/design-outline.md)。

## 目录结构

```
firmware/    MounRiver Studio 工程 zuoye/（User/ 下为自写源码，其余为官方驱动库）
tools/       PC 端上位机脚本（协议测试、历史导出、稳定性与断电注入记录）
tests/       测试用例、实测原始数据与结论
docs/        设计文档、协议定义、构建烧录说明
artifacts/   编译产物与 ROM/RAM 资源占用表
```

## 从零构建、烧录、运行

1. 安装 MounRiver Studio，按 `docs/build-and-flash.md` 导入 `firmware/zuoye/` 工程（工程名 zuoye，NoneOS / RISC-V / Executable / CH32V307VCT）并编译。
2. 用 WCH-Link 连接调试接口，在 MRS 中下载固件；也可按文档走 WCHISPTool 串口 ISP。
3. USB-TTL 接 PA9/PA10，PC 端打开串口工具（默认 115200），按 `docs/protocol.md` 的帧格式发版本查询命令，收到应答即表示链路正常。
4. 运行 `tools/` 下的上位机脚本完成协议测试与数据导出。

> MRS 工程骨架已纳入仓库，可完成第 1、2 步；固件功能代码与 PC 上位机脚本尚未落地，第 3、4 步待代码实现后可用。

## 开发进度

- [x] 明确硬件环境、烧录方式与引脚分配（LED1 已连 PA0）
- [x] 定义通信协议草案与模块划分
- [x] 建立 MRS 工程并纳入版本管理
- [ ] 驱动层：ADC 双通道、定时采样、PWM、USART 帧收发、Flash 擦写、RTC 时间戳
- [ ] 应用层：协议栈、记录环形管理、参数双备份、软启动与告警回差
- [ ] NFR-1 ~ NFR-7 逐条实测并归档原始数据
- [ ] 设计报告 PDF、使用文档、编译产物与资源占用表
