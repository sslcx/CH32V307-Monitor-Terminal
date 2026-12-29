# 附录：第三方组件、代码量与版本记录

供设计报告附录章节使用。

## 一、第三方组件 / 代码来源清单

作业规定"不得整体复制他人教程工程或开源项目"，本项目仅把沁恒官方例程包作为**驱动层**参考，
应用层（协议、Flash 记录管理、参数掉电保护、软启动与告警调度）全部自主实现并在
`docs/design-outline.md` 中论证设计决策。

| 组件 | 来源 | 用途 | 是否修改 |
| --- | --- | --- | --- |
| CH32V30x 标准外设库 `Peripheral/inc` + `Peripheral/src` | 沁恒 CH32V307EVT 例程包 `EXAM/SRC/Peripheral`（工程创建时由 MRS 生成） | GPIO / USART / ADC / TIM / FLASH / RCC / NVIC 等寄存器级驱动 | 未修改 |
| `Core/core_riscv.c`、`Startup/startup_ch32v30x_D8C.S`、`Ld/Link.ld` | 同上，MRS 工程模板 | RISC-V 内核支持、启动文件、链接脚本 | 未修改 |
| `Debug/debug.c/.h` | 同上 | `printf` 与 `Delay_Us/Ms` | 未修改 |
| `User/system_ch32v30x.c/.h`、`ch32v30x_it.c/.h`、`ch32v30x_conf.h` | 同上，MRS 工程模板（位于 User/ 下便于编译） | 时钟初始化、中断向量占位、外设库配置 | 未修改 |
| `EXAM/ADC/Internal_Temperature`、`EXAM/FLASH/FLASH_Program`、`EXAM/TIM/PWM_Output` | 沁恒 CH32V307EVT 例程包 | **仅作驱动层 API 用法与时序参考**（ADC 通道切换、Flash 页擦写、TIM PWM 初始化） | 未复制工程，仅参考 |
| `McuCompilerDll.dll` / OpenOCD / `wch-riscv.cfg` | MounRiver Studio 3 自带 | 命令行构建与 WCH-Link 烧录（仅 PC 端工具链，不进入固件） | 未修改 |
| 《WCH-Link 使用说明》《CH32V30x 评估板说明书》《CH32V307DS0》 | 沁恒官方资料 | 接线、串口通道、引脚复用、烧录方式确认 | 文档引用 |

**未使用**：任何 RTOS（FreeRTOS / RT-Thread / TencentOS）、任何开源协议栈或第三方算法库。
CRC16-CCITT 为按标准多项式自行实现的约 20 行代码。

## 二、代码量统计

统计口径：`.c` / `.h` / `.S` 文件行数（`wc -l` 等价），不含空行剔除、不含 `obj/` 构建产物。

| 类别 | 文件数 | 行数 |
| --- | --- | --- |
| 自研应用层（`User/` 下本项目新写） | 16 | 1826 |
| 官方模板文件（位于 `User/` 下，未修改） | 7 | 1147 |
| 官方驱动库 / 启动 / 链接脚本（`Peripheral`、`Core`、`Debug`、`Startup`） | 60 | 32935 |
| **固件工程合计** | **83** | **35908** |
| PC 端 Python 工具（`tools/*.py`） | 4 | 957 |

自研应用层文件明细：

| 文件 | 行数 | 文件 | 行数 |
| --- | --- | --- | --- |
| `main.c` | 369 | `record_store.c` | 222 |
| `param_store.c` | 195 | `uart_io.c` | 163 |
| `adc_sampler.c` | 200 | `pwm_out.c` | 123 |
| `protocol.c` | 107 | `app_config.h` | 87 |
| `alarm.c` | 73 | `timebase.c` | 54 |
| `protocol.h` | 49 | `record_store.h` | 46 |
| `param_store.h` | 41 | `adc_sampler.h` | 35 |
| `alarm.h` | 30 | `pwm_out.h` | 27 |
| `uart_io.h` | 25 | `timebase.h` | 13 |

PC 端工具：`terminal_tool.py`（协议测试与指标采集）、`mrs_flash.py`（WCH-Link 私有通道烧录）、
`reset_injection_test.py`（20 次复位注入）、共约 957 行。

资源占用（NFR-5，见 `artifacts/size.txt`）：text 16032 B、data 160 B、bss 3036 B（含 2048 B 栈），
ROM 12.2% / RAM 9.8%，均远低于 128 KB / 32 KB 上限。

## 三、版本管理记录

仓库：`https://github.com/sslcx/CH32V307-Monitor-Terminal`，分支 `main`，
提交信息按开发阶段撰写，反映真实开发过程（非最后一天一次性上传）。

| 提交 | 时间 | 内容 |
| --- | --- | --- |
| `0a9d7cc` | 12-28 15:20 | 初始化仓库骨架：目录结构、引脚分配、构建烧录说明、协议草案与模块划分 |
| `73de0a0` | 12-28 15:20 | 确认实际接线：LED1 连 PA0，暂不接 PC3，补充三态编码说明 |
| `96e2178` | 12-28 15:42 | 纳入 MRS 工程 zuoye 与构建配置，修正 .gitignore 保留 Debug 源码 |
| `b56c4ce` | 12-28 16:00 | 第 1 步固件：ADC 双通道周期采样、1 ms 时基、协议帧收发；新增 Makefile 与 PC 端工具 |
| `e3c8ee3` | 12-28 16:26 | 打通 WCH-Link 私有通道烧录（`mrs_flash.py`），补充读保护调试案例 |
| `9af60e4` | 12-28 16:32 | 更正串口通道描述：COM3 即 WCH-LinkE 自带 CDC 串口 |
| `898d59d` | 12-28 16:50 | 修复应答时延测量偏差与 ADC 通道切换首值无效；新增 latency 命令与 5 个调试案例 |
| `0c0660e` | 12-28 17:31 | v0.2.0 全功能固件：PWM 软启动、Flash 记录、参数双备份、告警回差、LED 三态；补齐命令集与实测文档 |
| `73ddbff` | 12-28 17:32 | 补充附录（第三方组件清单/代码量统计/版本记录）与编译产物归档 |
| `4d3c1bc` | 12-28 17:53 | 按作业模板套版生成设计报告（docx + PDF，17 页） |
| `2eb03e1` | 12-28 19:38~20:08 | 修复冷启动 ADC 上电基准未稳定导致双通道满量程；补齐 NFR-3 30 分钟稳定性原始数据、封面分工与最终版设计报告 |
| `c20431c` | 12-28 21:31~21:45 | 增加串口助手直读 ASCII 文本行、ADC 满量程拒绝与自恢复、温度范围钳位；修正上位机温度有符号解析；补案例 11 并重导设计报告 |
| `63df8b8` | 12-29 11:00~11:18 | 修复冷启动 USART1 TC 首字节死等（先写 DR 再等 TC），命令行全量 `make clean` 避免与 MRS 共用 obj 混编；补案例 12 并重导设计报告 |
| 最终提交（见 `git log`） | 12-29 12:38~12:50 | 上电默认仅输出纯 ASCII 文本行、收到上位机合法命令后自动开启二进制上报，串口助手不再出现二进制乱码；补案例 13 并重导设计报告 |
