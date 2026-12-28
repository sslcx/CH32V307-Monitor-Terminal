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
make flash           # WCH-Link(OpenOCD) 烧录并复位运行
make clean
```

工具链路径默认 `D:/yingyong/MRS/MounRiver_Studio3/resources/app/resources/win32`，安装位置不同可用 `make MRS_ROOT=...` 覆盖。用到的组件（均随 MRS 安装，无需额外安装）：

| 组件 | 路径（相对 MRS 的 `resources/app/resources/win32`） |
| --- | --- |
| 编译器 | `components/WCH/Toolchain/RISC-V Embedded GCC/bin/riscv-none-embed-gcc.exe` |
| 构建工具 | `others/Build_Tools/Make/bin/make.exe` |
| 烧录器 | `components/WCH/OpenOCD/OpenOCD/bin/openocd.exe` + `wch-riscv.cfg` |

编译参数与 MRS 工程 `.cproject` 一致：`-march=rv32imacxw -mabi=ilp32 -Os -std=gnu99 -ffunction-sections -fdata-sections -fsigned-char`，链接 `-T Ld/Link.ld -nostartfiles --specs=nano.specs --specs=nosys.specs --gc-sections`。

### B. MounRiver Studio 图形界面

1. 打开 MRS，导入 `firmware/zuoye/` 工程，工程名 `zuoye`，NoneOS / RISC-V / Executable / CH32V307VCT。
2. 工程自带 `Ld/Link.ld`，生效配置为 FLASH 288K / RAM 32K；构建输出目录为 `obj/`，编译配置已开启 Create flash image、Create extended listing、Print size。
3. 编译，产物落在 `obj/`（`.elf`、`.hex`、`.map`）。
4. 把 `.hex`（或 `.elf`）与资源占用表复制到 `artifacts/` 一并提交。

## 烧录

**主选：WCH-Link 调试下载**

`make flash` 走 OpenOCD 的 `wch-riscv.cfg`（WCH-LinkE，SDI 两线调试，6 MHz），等价于 MRS 的 Download 按钮。

> **读保护**：芯片处于读保护状态时写入会被拒绝（OpenOCD 报 `Read-Protect Status Currently Enabled`）。此时先在 MRS 工具栏的下载配置窗口点 **Disable Read-Protect**（见 `PUB/SCHPCB` 同包的《WCH-Link 使用说明》4.1 节），再执行 `make flash`；纯 OpenOCD 的 `flash protect ... off` 只能临时改变状态，不能替代该操作。首次烧录后一般不再出现。

**备选：WCHISPTool 串口 ISP**

- 串口管脚 PA9(TX) / PA10(RX)，正好与 USB-TTL 同一对接线
- BOOT0 接 VCC、BOOT1 接地，串口或 USB 连 PC
- 打开 WCHISPTool，选择下载方式、选择 `.hex` / `.bin`、勾选芯片配置后下载
- BOOT0 接地，重新上电运行 APP

报告中说明最终选用的烧录方式。

## 资源占用表（NFR-5）

指标要求 ROM ≤ 128 KB、RAM ≤ 32 KB，以编译产物为准并在报告中给出占用表。

- 从 `.map` 文件取 `.text` + `.rodata`（ROM）、`.data` + `.bss` + 栈（RAM）；或用 MRS 工具链自带的 `riscv-none-embed-size` 直接读 `.elf`（`make size` 已封装）。
- 注意 `Link.ld` 生效配置是 `FLASH 288K / RAM 32K`，编译器不会自动把 ROM 卡在 128K，需要自己控制代码规模并核对产物。

当前实测（`riscv-none-embed-size obj/terminal.elf`，第 1 步固件）：

| 阶段 | text (ROM) | data | bss | RAM 合计 | 占 128K/32K 上限 |
| --- | --- | --- | --- | --- | --- |
| 官方 printf 空工程 | 7184 B | 152 B | 2068 B | 2220 B | 5.5% / 6.8% |
| 第 1 步（ADC 双通道 + 协议 + 时基） | 10484 B | 160 B | 2532 B | 2692 B | 8.0% / 8.2% |

bss 中含链接脚本预留的 2048 B 栈；RAM 合计按 data + bss 计。
