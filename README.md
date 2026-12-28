# CH32V307VCT6 多通道监测与记录终端

《单片机及应用》期末综合作业 · 小组 31

## 这个工程做什么

在一片 CH32V307VCT6 上跑一款监测记录终端：持续采集片内温度传感器和内部基准电压，按可配置周期平滑处理后把带时间戳的记录循环写进片内 Flash；通过自定义串口协议与 PC 交互（实时上报、参数配置、版本查询、历史数据分页导出）；按设定目标用 PWM 驱动板载 LED，目标变化软启动不跳变；超过阈值时告警并联动安全输出，异常可自动恢复。除核心板外不接任何外部器件。

## 硬件与环境

| 项 | 说明 |
| --- | --- |
| 主控 | CH32V307VCT6 核心板 |
| 通信 | WCH-LinkE 自带 CDC 虚拟串口（COM3），其 RX/TX 排针接 USART1（PA9-TX / PA10-RX），115200 |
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

1. 安装 MounRiver Studio（其自带 RISC-V 工具链、make 与 OpenOCD），在 `firmware/zuoye/` 下执行 `make` 完成命令行构建；或按 `docs/build-and-flash.md` 导入 MRS 工程编译。
2. WCH-Link 接调试接口，`make flash` 烧录（首次若提示读保护，先在 MRS 下载配置里点 Disable Read-Protect）。
3. WCH-LinkE 的 CDC 虚拟串口（设备管理器中为 `WCH-Link SERIAL (COM3)`）直接连 PC，执行 `python tools/terminal_tool.py version --port COM3`，收到版本应答即表示链路正常。WCH-LinkE 板上的 RX/TX 排针需接 PA9/PA10 并共地（《WCH-Link 使用说明》1.3 节）。
4. 用 `tools/terminal_tool.py` 的 `set-period` / `monitor` / `inject-errors` 完成协议测试、周期与断链统计、错误帧拦截验证并导出 CSV。

> 当前已完成第 1 步固件（ADC 双通道 + 1 ms 时基周期采样 + 协议帧收发）与 PC 端协议工具；PWM 软启动、Flash 记录、参数掉电保护、告警回差与 NFR 全量实测待后续步骤。

## 开发进度

- [x] 明确硬件环境、烧录方式与引脚分配（LED1 已连 PA0）
- [x] 定义通信协议草案与模块划分
- [x] 建立 MRS 工程并纳入版本管理，接通 GitHub 远程
- [x] 命令行构建脚本（Makefile）与 WCH-Link 私有通道烧录（`tools/mrs_flash.py`，实测烧录+回读校验通过）
- [x] 第 1 步固件：ADC 双通道、1 ms 时基周期采样、USART 帧收发、协议栈 v0.1
- [x] PC 端协议工具 `tools/terminal_tool.py`（自测/版本/时延实测/改周期/错误帧注入/稳定性统计）
- [x] 第 1 步实测回归：NFR-1 应答 4.53 ms、NFR-2 周期偏差 0.12%、NFR-4 错误帧全拦截，详见 `docs/verification.md`
- [ ] 驱动层：PWM 软启动、Flash 擦写、参数掉电双备份、告警回差
- [ ] 应用层：记录环形管理、历史分页导出、异常恢复链路
- [ ] NFR-1 ~ NFR-7 逐条实测并归档原始数据
- [ ] 设计报告 PDF、使用文档、编译产物与资源占用表
