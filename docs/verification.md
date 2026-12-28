# 测试与验证记录

测试环境：CH32V307VCT6 核心板 + WCH-LinkE（固件 2.21，RISC-V 模式），
WCH-LinkE 自带 CDC 虚拟串口 `WCH-Link SERIAL (COM3)`，115200-8-N-1，
固件为第 1 步（ADC 双通道 + 1 ms 时基 + 协议栈 v0.1）修复后版本。

PC 端工具：`tools/terminal_tool.py`；烧录：`tools/mrs_flash.py` / `make flash`。

## 已测指标

| 指标 | 要求 | 实测 | 结论 |
| --- | --- | --- | --- |
| NFR-1 命令应答 | ≤50 ms | 20 次，平均 4.53 ms，最大 5.49 ms，最小 4.06 ms | 达标 |
| NFR-2 1 s 周期偏差 | ≤±5% | 8 s 监测，平均 1000.2 ms，最大偏差 1.2 ms (0.12%) | 达标 |
| NFR-4 差错帧拦截 | 错误帧不得被执行 | 注入 30 条差错帧，收到 23 条 NAK（CRC 8 / 帧格式 8 / LEN 越界 7），周期被误改为 9999 的上报 0 条 | 达标 |
| NFR-5 ROM / RAM | ≤128 KB / ≤32 KB | text 10604 B、data 160 B、bss 2532 B（含 2048 B 栈），约 8.1% / 8.2% | 达标 |
| FS-1 双通道采集 | 片内 ≥2 路、可平滑 | 温度传感器 ch16 原始 1788~1791，内部基准 ch17 原始 1546~1547，换算 16.0°C / 1246 mV，数值合理 | 达标 |
| FS-4 参数立即生效 | 改周期立即生效 | `set-period 500` → ACK 回带 500，随后上报 period=500；`set-period 1000` 恢复 | 达标 |

原始数据：`artifacts/nfr1_latency.csv`（20 次应答时延）、
`artifacts/nfr2_period.csv`（8 帧上报，含设备时间戳与原始值）。

NFR-3（连续 30 分钟）、NFR-4 断电/复位注入 ≥20 次、NFR-6 告警触发、
NFR-7 第三方复现待后续阶段实测。

## 调试案例（现象 → 定位 → 根因 → 修复）

### 案例 1：命令行烧录始终被读保护拒绝

- **现象**：`make flash`（OpenOCD `program`）报 `Read-Protect Status Currently Enabled`；
  在 MRS 下载配置窗口点 Disable Read-Protect 后，`flash protect_check 0` 显示
  `Code Read-Protect status Disable`、`flash erase_sector` 也成功，但写入仍被拒。
- **定位**：逐一试过 `program`、`flash write_image [erase|unlock]`、
  `flash write_bank`、`flash protect 0 0 last off`、`code_erase`、GDB `load`、
  降速到 100 kHz、`pow3v3` 电源循环，均失败；查 MRS 扩展代码发现其下载走
  `McuCompilerDll.dll` 私有协议，与 OpenOCD 不是同一条路径。
- **根因**：WCH-LinkE 固件内部缓存了读保护状态，OpenOCD 的 `flash protect off`
  只改了芯片选项字节、刷新不了该缓存；MRS 的 `MRSFunc_FlashOperationExB` 可在
  一次操作中带上「解除代码保护」标志（flags 32）完成解锁与烧录。
- **修复**：写 `tools/mrs_flash.py` 用 ctypes 直接调 DLL，`make flash` 一键完成
  关保护+全擦+编程+校验+复位；OpenOCD 方式保留为 `make flash-ocd` 备用。
  烧录后用 `verify_image` 回读确认 `VERIFY_OK`。

### 案例 2：把 WCH-Link 的 CDC 串口误判为"不桥接 MCU 串口"

- **现象**：烧录后扫 COM3 的 9600~921600 全为噪声、无 ASCII 字节，据此判断
  COM3 不桥接 PA9/PA10，需要另插 USB-TTL。
- **定位**：改用协议帧主动查询，`version` 立刻收到 ACK `0.1.0 Dec 28 2026`；
  查《WCH-Link 使用说明》1.1/1.3 节确认 WCH-Link 自带一路串口，板上 RX/TX 排针
  即收发脚。
- **根因**：那次原始字节扫描与 OpenOCD `verify_image` 并行，后者执行 `init; halt`
  把芯片挂住，MCU 并未发出数据；且扫描只做被动读取、没有发命令，导致误判。
- **修复**：撤销"必须插 USB-TTL"的结论，改用 COM3 直连；更正 README、
  hardware.md、build-and-flash.md 中的通信通道描述。

### 案例 3：NFR-1 应答时延"稳定超 50 ms"

- **现象**：`version` 连测 5 次为 58.7 / 57.7 / 57.0 / 54.2 / 53.6 ms，
  均超过 NFR-1 的 ≤50 ms。
- **定位**：改用非阻塞轮询读串口，同一条命令实测仅 1.7 ms；对照工具源码发现
  `read_frames` 用 `ser.read(4096)` 配 `timeout=0.05`，测值紧贴 50 ms 超时。
- **根因**：Windows 下 WCH-LinkE 的 CDC 驱动把数据延迟批量提交给应用，
  阻塞读取要等满一次超时才返回，约 50 ms 的系统性偏差被算进了应答时延，
  并非固件处理慢。
- **修复**：`read_frames` 改为非阻塞轮询 + `perf_counter` 计时；新增 `latency`
  子命令一次打开串口连续测 N 次，20 次实测平均 4.53 ms、最大 5.49 ms，达标。

### 案例 4：ADC 两路读数接近满量程、温度 6137.6°C

- **现象**：上报 `T_raw=4093 Vref_raw=4093 T=6137.6C Vref=3297mV`，
  两路都顶到接近 4095，温度换算结果明显不合理。
- **定位**：对照官方 `EXAM/ADC/Internal_Temperature` 例程，配置（分频 Div8、
  采样时间 239.5 cycles、校准值补偿）一致，差别在于官方 `Get_ADC_Average`
  每次转换间隔 `Delay_Ms(5)`，且只对同一通道连续读；本项目在同一周期内
  在 ch16 / ch17 之间切换通道、每路只读一次、无延时。
- **根因**：ADC 切换通道后采样电容需重新充电，首次转换结果无效；
  两个通道来回切换时每次都取到了无效值，恰好接近满量程，
  再经 `TempSensor_Volt_To_Temper` 放大成荒谬温度。
- **修复**：`adc_read_channel` 改为「丢弃首次转换 + Delay_Us(20) + 正式转换」；
  启动横幅增加打印校准值便于诊断。修复后 T_raw≈1790、Vref_raw≈1547、
  T=16.0°C、Vref=1246 mV，均在合理范围。

### 案例 5：PC 端命令帧偶发丢失

- **现象**：`version` 时好时坏，注入测试中出现 `NAK 帧格式错误`，
  说明固件收到了残缺帧；`latency` 连续 20 次只收到 1 次应答。
- **定位**：对比"打开串口后只设一次 timeout"与"每次读前重设 timeout"，
  前者稳定、后者大量丢帧；并发现打开串口后立刻 `write` 会偶发丢字节。
- **根因**：Windows 下反复调用 `SetCommTimeouts` 会干扰 WCH-LinkE CDC 传输；
  CDC 刚打开时链路尚未稳定。
- **修复**：`open_serial` 打开时一次设好 `timeout=0`（全程非阻塞）、等待
  100 ms 再清输入缓冲，中途不再改串口参数；`warmup_link` 先发一帧预热且不计入
  统计。修复后 20/20 次命令全部收到 ACK，selftest / set-period / inject-errors /
  monitor 回归全部通过。
