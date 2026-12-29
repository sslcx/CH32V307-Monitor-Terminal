# 构建、烧录与资源占用

## 环境

- MounRiver Studio（MRS，基于 Eclipse CDT），Windows
- 工程文件为官方例程包同款 `.wvproj`（MRS 工程）与 `.project` / `.cproject`（Eclipse 工程）
- 驱动层头文件来自沁恒 CH32V307EVT 例程包的 `EXAM/SRC/Peripheral`，来源在报告附录中登记

## 构建（两种方式，结果一致）

### A. 命令行（NFR-7 第三方复现用，推荐）

工程根目录 `firmware/zuoye/` 下带 `Makefile`，直接调用 MRS 自带的 RISC-V 工具链，不需要打开 IDE：

```
make                # 编译出 obj/terminal.elf/.hex/.bin/.lst/.map 并打印 size
make size           # 单独打印 ROM/RAM 占用
make flash           # WCH-Link 私有通道烧录 hex 并复位运行（推荐）
make rpt-status     # 查询芯片读保护状态
make flash-ocd      # OpenOCD 烧录 elf（备用）
make clean
```

工具链路径默认 `D:/yingyong/MRS/MounRiver_Studio3`，安装位置不同可用 `make MRS_INSTALL=...`（或单独覆盖 `MRS_ROOT`）与 `make PYTHON=...` 调整。用到的组件（均随 MRS 安装，无需额外安装）：

| 组件 | 路径（相对 MRS 的 `resources/app/resources/win32`） |
| --- | --- |
| 编译器 | `components/WCH/Toolchain/RISC-V Embedded GCC/bin/riscv-none-embed-gcc.exe` |
| 构建工具 | `others/Build_Tools/Make/bin/make.exe` |
| 烧录器（主选） | `components/WCH/Others/CommunicationLib/default/McuCompilerDll.dll`（经 `tools/mrs_flash.py` 调用） |
| 烧录器（备用） | `components/WCH/OpenOCD/OpenOCD/bin/openocd.exe` + `wch-riscv.cfg` |

编译参数与 MRS 工程 `.cproject` 一致：`-march=rv32imacxw -mabi=ilp32 -Os -std=gnu99 -ffunction-sections -fdata-sections -fsigned-char`，链接 `-T Ld/Link.ld -nostartfiles --specs=nano.specs --specs=nosys.specs --gc-sections`。

### B. MounRiver Studio 图形界面

1. 打开 MRS，导入 `firmware/zuoye/` 工程，工程名 `zuoye`，NoneOS / RISC-V / Executable / CH32V307VCT。
2. 工程自带 `Ld/Link.ld`，生效配置为 FLASH 288K / RAM 32K；构建输出目录为 `obj/`，编译配置已开启 Create flash image、Create extended listing、Print size。
3. 编译，产物落在 `obj/`（`.elf`、`.hex`、`.map`）。
4. 把 `.hex`（或 `.elf`）与资源占用表复制到 `artifacts/` 一并提交。

## 烧录

**主选：WCH-Link 私有通道（等价 MRS 的 Download 按钮）**

`make flash` 调用 `tools/mrs_flash.py`，通过 MRS 自带的 `McuCompilerDll.dll` 依次执行 `McuCompiler_OpenDevice` → `MRSFunc_GetLinkedMCUID` → `MRSFunc_QueryRProtect` → `McuCompiler_SetTargetChip` → `MRSFunc_FlashOperationExB`。最后一次调用用位掩码一次完成解除代码保护(32) + 全擦(8) + 编程(4) + 校验(2) + 复位运行(1)，默认 flags=47，CLK 速度 Low(3)，编程地址 0x08000000。

实测输出（2026-12-28）：

```
OpenDevice -> 0
GetDeviceVersion -> 41 (major=2, minor=0)     # WCH-LinkE 固件 2.21
GetLinkedMCUID   -> 6                          # CH32V30x 芯片 ID
QueryRProtect    -> 4 (保护已解除)
SetTargetChip    -> 0
FlashOperationExB -> 0 (成功)
```

烧录后可用 OpenOCD `verify_image obj/terminal.elf` 回读校验，实测 `VERIFY_OK`。

> **不要混用 MRS 与命令行共用 `obj/`（调试案例 12）**：MRS 会在 `obj/` 写入自己的
> `.compile_c_flags`、`.sources_list`、`makefile`，与命令行增量编译混用会产生不一致的目标文件。
> 若在 MRS 中编译/下载过，走命令行前先 `make clean && make flash` 全量重编译；
> 反之亦然，避免串口无输出或 ADC 读数异常。

`mrs_flash.py` 内置最多 5 次重试（间隔 300 ms）：WCH-LinkE 私有通道偶发返回
103/104（多出现在刚被调试器挂起或芯片正在跑含 Flash 操作的固件之后），
属链路瞬态，重试一次即可恢复，避免 NFR-7 第三方复现时误判为构建失败。

> **串口助手验收显示设置（调试案例 13）**：上电默认只发纯 ASCII 文本行，
> 串口助手选 COM3、115200-8-N-1、**只勾 ASCII / 关闭 HEX**，即可看到干净的
> `T= 12.0C Vref=1227mV period=1000ms seq=... state=0 PWM=300/300`。
> 若同时勾了 HEX 与 ASCII，同一字节流会在两个视图里互相「变乱码」；
> 跑过上位机后固件会保持二进制上报开启，复位或重新上电即可回到纯文本默认态。

> **读保护这个坑（调试案例）**：芯片读保护开启时，OpenOCD 的 `program` / `flash write_image [erase|unlock]` / `flash write_bank` 一律报 `Read-Protect Status Currently Enabled`；在 MRS 下载配置窗口点 **Disable Read-Protect** 后，`flash protect_check 0` 显示 `Code Read-Protect status Disable`、`flash erase_sector` 也成功，但 OpenOCD 写路径仍被拒。原因是 WCH-LinkE 固件内部缓存了保护状态，OpenOCD 的 `flash protect ... off` 只改了芯片选项字节、刷新不了该缓存；而 MRS 的下载走 `McuCompilerDll.dll` 私有协议，能在同一次 FlashOperation 内带上「解除代码保护」标志。结论：命令行烧录必须走 DLL 通道，`make flash-ocd` 仅作备用。详见《WCH-Link 使用说明》4.1 节。

**备选：WCHISPTool 串口 ISP**

- 串口管脚 PA9(TX) / PA10(RX)，正好与 WCH-LinkE 的 RX/TX 排针同一对接线
- BOOT0 接 VCC、BOOT1 接地，串口或 USB 连 PC
- 打开 WCHISPTool，选择下载方式、选择 `.hex` / `.bin`、勾选芯片配置后下载
- BOOT0 接地，重新上电运行 APP

报告中说明最终选用的烧录方式。

## 资源占用表（NFR-5）

指标要求 ROM ≤ 128 KB、RAM ≤ 32 KB，以编译产物为准并在报告中给出占用表。

- 从 `.map` 文件取 `.text` + `.rodata`（ROM）、`.data` + `.bss` + 栈（RAM）；或用 MRS 工具链自带的 `riscv-none-embed-size` 直接读 `.elf`（`make size` 已封装）。
- 注意 `Link.ld` 生效配置是 `FLASH 288K / RAM 32K`，编译器不会自动把 ROM 卡在 128K，需要自己控制代码规模并核对产物。

实测演进（`riscv-none-embed-size obj/terminal.elf`）：

| 阶段 | text (ROM) | data | bss | RAM 合计 | 占 128K/32K 上限 |
| --- | --- | --- | --- | --- | --- |
| 官方 printf 空工程 | 7184 B | 152 B | 2068 B | 2220 B | 5.5% / 6.8% |
| 第 1 步（ADC 双通道 + 协议 + 时基） | 10484 B | 160 B | 2532 B | 2692 B | 8.0% / 8.2% |
| 第 1 步修复后（ADC 首值丢弃 + 校准值打印） | 10604 B | 160 B | 2532 B | 2692 B | 8.1% / 8.2% |
| **v0.2.0 全功能（采集/控制/存储/通信）** | **14448 B** | **160 B** | **3036 B** | **3196 B** | **11.0% / 9.8%** |
| **最终版（+ 串口文本行 + ADC 满量程自恢复 + 按需二进制上报）** | **16032 B** | **160 B** | **3036 B** | **3196 B** | **12.2% / 9.8%** |

bss 中含链接脚本预留的 2048 B 栈；RAM 合计按 data + bss 计。全功能版离上限仍有很大余量。
