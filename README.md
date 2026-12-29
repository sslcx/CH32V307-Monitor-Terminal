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
4. 用 `tools/terminal_tool.py` 完成协议测试与实测数据采集，常用子命令：

| 子命令 | 用途 |
| --- | --- |
| `version` / `status` / `get-param` | 版本查询、系统状态、运行参数读回 |
| `set-period` / `set-cal` / `set-output` / `set-alarm` | 参数配置（立即生效、掉电保存） |
| `set-output <target> <ramp_ms>` | 触发 PWM 软启动 |
| `trigger <0\|1\|2>` | 清除 / 强制告警 / 强制故障（NFR-6 现场触发） |
| `monitor --duration N --csv X` | 连续监测、周期偏差与断链统计，导出 CSV |
| `latency --count 20 --csv X` | NFR-1 应答时延逐次实测 |
| `inject-errors --count 30` | 差错帧批量注入，验证全部拦截 |
| `history --start 1 --count 28 --csv X` | 历史记录分页导出 |
| `selftest` | 纯 PC 端协议自测（无需板子） |

20 次复位注入用 `python tools/reset_injection_test.py --count 20 --csv artifacts/nfr4_reset.csv`。
完整命令与帧格式见 [docs/protocol.md](docs/protocol.md)，逐条实测数据见 [docs/verification.md](docs/verification.md)。

> 固件 v0.2.0 已实现全部 7 项 FS；NFR-1~7 全部实测达标，NFR-3 连续 30 分钟 1800 帧无断链、设备时间戳严格 1000 ms 步进（原始数据 `artifacts/nfr3_stability.csv`）。

### 不用上位机也能看：串口助手直读

打开串口助手选 COM3、115200-8-N-1、**只勾 ASCII / 关闭 HEX 显示**（**先确认没被其他程序占用**），
上电默认只输出纯文本，零二进制乱码，每秒一行人话，例如：

```
T= 12.0C Vref=1227mV period=1000ms seq=1838 state=0 PWM=300/300
```

设备收到上位机任意合法命令帧后会自动并行开启 0x02 二进制上报供 `tools/terminal_tool.py` 解析；
纯文本不含 `0xAA55`，不会干扰协议对齐。若此前跑过上位机使二进制上报已开启，复位或重新上电即可回到纯文本视图。


## 开发进度

- [x] 明确硬件环境、烧录方式与引脚分配（LED1 已连 PA0）
- [x] 定义通信协议草案与模块划分
- [x] 建立 MRS 工程并纳入版本管理，接通 GitHub 远程
- [x] 命令行构建脚本（Makefile）与 WCH-Link 私有通道烧录（`tools/mrs_flash.py`，实测烧录+回读校验通过）
- [x] 第 1 步固件：ADC 双通道、1 ms 时基周期采样、USART 帧收发、协议栈 v0.1
- [x] PC 端协议工具 `tools/terminal_tool.py`（自测/版本/时延实测/改周期/错误帧注入/稳定性统计）
- [x] 第 1 步实测回归：NFR-1 应答 4.53 ms、NFR-2 周期偏差 0.12%、NFR-4 错误帧全拦截
- [x] v0.2.0 全功能固件：PWM 线性软启动、Flash 记录循环覆盖、参数双备份、告警回差、LED 三态
- [x] 通信协议补齐 0x11~0x15 / 0x20 / 0x21 / 0x30 命令与历史分页导出
- [x] NFR-1/2/4/5/6/7 逐条实测并归档原始数据（详见 `docs/verification.md`）
- [x] NFR-3 三十分钟稳定性监测（1800 帧无断链、设备时间戳严格 1000 ms，`artifacts/nfr3_stability.csv`）
- [x] 设计报告 PDF 与源文件（`report/设计报告.pdf` / `report/设计报告.docx`，按作业模板套版）
- [x] 附录（第三方组件清单/代码量统计/版本记录）与编译产物归档（`artifacts/terminal.hex`、`artifacts/size.txt`）
- [x] 串口助手直读 ASCII 文本行 + ADC 满量程拒绝/自恢复 + 上位机温度符号位修正（案例 11）
- [x] 修复冷启动 USART1 TC 首字节死等；命令行构建前 `make clean` 避免与 MRS 混编（案例 12）
- [x] 上电默认仅输出纯 ASCII 文本行，收到上位机合法命令后自动开启二进制上报（案例 13）

## 设计报告

按 `大作业模版.docx` 的版式与章节骨架套版生成，正文中文仿宋、西文 Times New Roman、小四、固定 24 磅行距，图表名五号（表名在表上、图名在图下）。源文件为 `report/设计报告.docx`，提交版为 `report/设计报告.pdf`。报告内容取自本目录 `docs/` 下设计文档、`docs/verification.md` 的逐条实测记录与 `artifacts/` 原始数据；封面组员表「负责的工作」已按实际分工填写。
