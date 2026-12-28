# 构建、烧录与资源占用

## 环境

- MounRiver Studio（MRS，基于 Eclipse CDT），Windows
- 工程文件为官方例程包同款 `.wvproj`（MRS 工程）与 `.project` / `.cproject`（Eclipse 工程）
- 驱动层头文件来自沁恒 CH32V307EVT 例程包的 `EXAM/SRC/Peripheral`，来源在报告附录中登记

## 构建

1. 打开 MounRiver Studio，导入 `firmware/zuoye/` 工程（File → Import → Existing Projects into Workspace），工程名 `zuoye`，NoneOS / RISC-V / Executable / CH32V307VCT。
2. 工程自带 `Ld/Link.ld`，生效配置为 FLASH 288K / RAM 32K；构建输出目录为 `obj/`，MRS 编译配置已开启 Create flash image、Create extended listing、Print size，可得到 `.hex`、`.lst` 和 size 输出。
3. 编译工程，产物落在工程 `obj/` 目录（`.elf`、`.hex`、`.map`）。
4. 把 `.hex`（或 `.elf`）与资源占用表复制到 `artifacts/` 一并提交。

## 烧录

**主选：WCH-Link 调试下载**

按评估板说明书：WCH-Link 连调试接口，点击 MRS 的 Download 按钮，在弹出界面选择下载。该界面同时提供查询/设置/解除读保护（重新上电生效）。

**备选：WCHISPTool 串口 ISP**

- 串口管脚 PA9(TX) / PA10(RX)，正好与 USB-TTL 同一对接线
- BOOT0 接 VCC、BOOT1 接地，串口或 USB 连 PC
- 打开 WCHISPTool，选择下载方式、选择 `.hex` / `.bin`、勾选芯片配置后下载
- BOOT0 接地，重新上电运行 APP

报告中说明最终选用的烧录方式。

## 资源占用表（NFR-5）

指标要求 ROM ≤ 128 KB、RAM ≤ 32 KB，以编译产物为准并在报告中给出占用表。

- 从 `.map` 文件取 `.text` + `.rodata`（ROM）、`.data` + `.bss` + 栈（RAM）；或用 MRS 工具链自带的 `riscv-none-embed-size` 直接读 `.elf`。
- 注意 `Link.ld` 生效配置是 `FLASH 288K / RAM 32K`，编译器不会自动把 ROM 卡在 128K，需要自己控制代码规模并核对产物。
