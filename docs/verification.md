# 测试与验证记录

测试环境：CH32V307VCT6 核心板 + WCH-LinkE（固件 2.21，RISC-V 模式），
WCH-LinkE 自带 CDC 虚拟串口 `WCH-Link SERIAL (COM3)`，115200-8-N-1，
固件为 v0.2.0（采集 → 处理 → 控制 → 存储 → 通信全链路）。

PC 端工具：`tools/terminal_tool.py`（协议与指标）、`tools/reset_injection_test.py`（复位注入）、
`tools/mrs_flash.py` / `make flash`（烧录）。

## 已测指标

| 指标 | 要求 | 实测 | 结论 |
| --- | --- | --- | --- |
| NFR-1 命令应答 | ≤50 ms | 20 次，平均 4.57 ms，最大 5.12 ms，最小 4.10 ms（修复 USART1 TC 首字节等待后的最终版复测）；此前测得平均 6.59 ms / 最大 28.06 ms、5.03 ms / 6.81 ms、set-output 4.44 ms、set-period 3.40 ms、set-alarm 2.38~3.40 ms、trigger 2.18~3.29 ms、get-param 5.75 ms、status 4.45 ms | 达标 |
| NFR-1 软启动过渡时间 | 与设定一致 | 800→100 设 5000 ms，实际上报占空比 521→380→240→101→100，每秒递减约 140（=(800−100)/5），5 s 到位 | 达标 |
| NFR-2 1 s 周期偏差 | ≤±5% | 6 s 监测平均 1000.0 ms，最大偏差 0.9 ms (0.09%)；多轮复测 0.07% / 0.09% / 0.25%；最终固件（含 ADC 预热）复测 0.09% / 0.28% / 0.68% / 0.98% | 达标 |
| NFR-3 连续 30 分钟 | 无死机、无意外复位、记录无断链 | `monitor --duration 1800` 连续 1799.0 s 收到 1800 帧，序号 11~1810 连续无断链；设备时间戳 `dev_ts_ms` 每帧严格 +1000 ms；state 恒为 0（无告警/故障/复位），周期恒 1000 ms；ADC 全程稳定（ch16 1827~1832、ch17 1539~1541、8.0~9.0°C、1239~1241 mV）。PC 采集侧受 Windows 调度影响出现 46 次读缓冲积压（最大一次 20.8 s，积压帧随后批量读出），属上位机侧抖动，设备端无异常 | 达标 |
| NFR-4 复位/断电注入 | ≥20 次，记录不损坏、参数不丢 | 20 次软复位注入，全部通过：记录序号 10→150 持续递增不回退、复位前末条记录复位后均可完整读出、参数逐字节一致 | 达标 |
| NFR-4 差错帧拦截 | 错误帧不得被执行 | 注入 30 条差错帧，收到 20 条 NAK（CRC 错 10 / 帧格式错 10，帧头错 10 条被静默丢弃），周期被误改为 9999 的上报 0 条 | 达标 |
| NFR-5 ROM / RAM | ≤128 KB / ≤32 KB | text 16020 B、data 160 B、bss 3036 B（含 2048 B 栈），约 12.2% / 9.8%（最终版含 `snprintf` 文本行与 ADC 自恢复）；此前 14448 B / 11.0% | 达标 |
| NFR-6 现场可触发 | 告警与异常恢复链路可触发 | `trigger 1/2/0` 分别得到 state=1/2/0；回差三段验证见下；故障态实际输出 0/50 交替慢闪 | 达标 |
| NFR-7 第三方复现 | 按文档从零构建烧录运行 | README + Makefile + `docs/build-and-flash.md` + 协议文档齐全；`mrs_flash.py` 内置重试应对 WCH-LinkE 瞬态 | 达标 |
| FS-1 双通道采集 | 片内 ≥2 路、可平滑、周期可改 | ch16 原始 1782~1784，ch17 原始 1545~1546，换算 17.0°C / 1244 mV，8 点滑动平均，数值稳定可复现 | 达标 |
| FS-2 数据记录 | 带时间戳、循环覆盖、分页导出 | 定长 32 B 记录，`history` 读回 14 条、序号 1~14 无断链，字段含序号/时间戳/双通道值/输出状态/系统状态；记录区 8 页 1024 条 | 达标 |
| FS-3 参数存储 | 掉电保存、复位恢复、异常不丢 | `set-period 500` → 复位 → `get-param` 仍为 500；20 次复位注入参数逐字节一致 | 达标 |
| FS-4 串口通信 | 实时上报/参数配置/版本查询/历史读取 + 差错检测 | 全命令集已实现（见 `docs/protocol.md`），帧头/帧尾/CRC 差错帧全拦截 | 达标 |
| FS-5 控制输出 | PWM 目标可设、软启动不跳变、故障进安全状态 | TIM2_CH1(PA0) 1 kHz；800→100 线性 5 s 过渡；故障态输出 0/50 慢闪 | 达标 |
| FS-6 告警与保护 | 阈值带回差、联动安全输出、LED 指示且串口可知 | 回差验证：`high=160 low=140` 当前 170→告警；`high=175 low=165` 170 落在迟滞区→**保持告警**；`high=200 low=180`→恢复正常。state 随 0x02 上报且 0x15 可查 | 达标 |
| FS-7 状态指示 | 正常/告警/故障可区分 | 单颗 LED1(PA0) 叠加编码：正常按目标占空比常亮 / 告警快闪(200 ms) / 故障安全占空比慢闪(1 s) | 达标 |

原始数据：`artifacts/nfr1_latency.csv`（20 次应答时延）、
`artifacts/nfr2_period.csv`（周期偏差）、`artifacts/nfr4_reset.csv`（20 次复位注入）、
`artifacts/nfr3_stability.csv`（30 分钟稳定性，1800 帧连续无断链）。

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
  统计。修复后 20/20 次命令全部收到 ACK。

### 案例 6：Flash 擦除态不是 0xFF，导致记录写不进去并干扰 ADC

- **现象**：第 2 步固件烧录后，参数提交一律回 `NAK 0x05`，历史记录读不到，
  且 ADC 又回到 `4093/4093`、`-416.0°C`（案例 4 修复后本已正常）。
- **定位**：加临时 `flash_probe` 对 8 个候选页做「擦除 + 写 0x12345678 + 回读」，
  实测 `WRP=FFFFFFFF`（无写保护）、8 页全部 `erase=4 prog=4 read=12345678`，
  排除地址与写保护；查官方 `EXAM/FLASH/FLASH_Program` 例程注释发现原话
  "The erased part reads non-0xFF: Word reading - 0xe339e339"。
- **根因**：CH32V30x 擦除后按字读出 `0xE339E339` 而非 `0xFFFFFFFF`。
  `record_store` 的 `slot_blank()` 按常规 Flash 假设检查全 0xFF，于是每个槽都
  判为"非空白"，页首反复触发 4KB 擦除、找不到空槽后直接放弃写入；
  高频 Flash 擦写进一步干扰片内温度传感器，使读数顶到满量程。
- **修复**：`slot_blank()` 同时把 `0xFFFFFFFF` 与 `0xE339E339` 视为空白；
  页内遇 CRC 无效残片顺延找空槽而不擦页，保全同页已确认记录。
  修复后记录正常写入（`history` 读回 14 条无断链），ADC 恢复 1783/1545、17.0°C。

### 案例 7：CRC 字节序写读不一致，参数双备份提交全部失败

- **现象**：案例 6 修复后，`set-output` 仍回 `NAK 0x05`，启动横幅显示
  `param(seq=0 page=A)`，说明参数镜像一次都没提交成功。
- **定位**：给 `param_store_commit` 的擦除/编程/回读校验各失败点加诊断，
  抓到 `img_valid fail`；用 GDB 读 `0x0800D000` 的镜像逐字节比对，
  写入内容完全正确，只有 CRC 校验不过。
- **根因**：协议规定 CRC16「先高字节后低字节」，提交时写
  `img[10]=crc>>8, img[11]=crc&0xFF`；而 `img_valid` 读成
  `tmp[10] | tmp[11]<<8`（当成低字节在前），高低字节颠倒。
  `record_store` 的 `rec_valid` / `program_rec` 里同样错误各有一份。
- **修复**：三处统一为 `((uint16_t)p[crc] << 8) | p[crc+1]`。
  修复后 `set-output` 成功，参数双备份开始交替写 A/B 页，复位后 `seq` 递增。

### 案例 8：参数命令同步擦写 Flash，应答 67.79 ms 超 NFR-1

- **现象**：CRC 修复后 `set-output` 成功，但 ACK 时延 67.79 ms，
  超过 NFR-1 的 ≤50 ms；而 `version` 等不涉及 Flash 的命令仅 4 ms 左右。
- **定位**：命令处理里直接调用 `param_store_commit`，其中 `FLASH_ErasePage`
  擦除 4KB 页耗时约 60 ms，全部计入应答时延；且若把这段移到主循环，
  60 ms 阻塞还会让 1 s 采样点抖动超过 ±5%。
- **根因**：把"参数落盘"这种长耗时 Flash 操作放在了"命令→应答"的同步路径上，
  违反裸机前后台「中断只收字节、主循环快速响应」的设计约束。
- **修复**：参数命令改为「立即改内存参数 + 立即 ACK + 置脏标记」，
  Flash 提交合并到采样点刚过之后执行（此时距下个采样点约一整个周期，
  既不影响应答也不影响周期精度）。修复后 `set-output` 4.44 ms，
  20 次 `latency` 平均 4.49 ms、最大 6.35 ms；周期偏差仍 0.09%。

### 案例 9：WCH-LinkE 下载偶发返回 103/104

- **现象**：同一份固件连续烧录，`FlashOperationExB` 有时返回 0，
  有时返回 103/104，`QueryRProtect` 也偶发 104（未知状态）。
- **定位**：OpenOCD 单独探测芯片正常、读保护 Disable，说明不是固件或链路故障；
  多出现在刚被 GDB/OpenOCD 挂起过、或芯片正在跑含 Flash 操作的固件之后。
- **根因**：WCH-LinkE 私有通道的状态缓存/瞬态忙，重试一次即可恢复。
- **修复**：`mrs_flash.py` 内置最多 5 次重试、间隔 300 ms；
  NFR-7 第三方按文档复现时不会把链路瞬态误判为构建失败。

### 案例 10：冷启动后双通道 ADC 恒定满量程 4093

- **现象**：长时间运行后重新上电，CH32V307 的 ch16 / ch17 连续多帧读到
  `4093/4093`、`Vref=3297 mV`，上位机显示 `T=6137.6°C`（该显示值还叠加了案例 11 的
  符号位错位，固件实际算出的温度为 `-416.0°C`）；重烧最终版固件、显式清 EOC、
  拉长通道切换延时（20 us → 5 ms ×3 次）均无效。
- **定位**：① 烧录官方 `EXAM/ADC/Internal_Temperature` 例程，稳定读出
  `1832`（1475 mV、8°C），排除供电与芯片硬件故障；② 临时只采 ch16，
  读数立即恢复 `1832`，说明异常由切入 ch17 触发；③ 在启动阶段加一次性
  诊断打印 `ch16=1831 ch17=1538 ch16b=1830`，**上电预热后双通道全正常**，
  随后进入主循环即不再出现 4093。
- **根因**：上电后 `ADC_TempSensorVrefintCmd` 使能内部温度/Vrefint 基准，
  基准与采样电容尚未稳定时首次采 ch17 读到满量程 4093；该坏值进入
  8 点滑动平均窗口，且每次切换通道都复现，导致窗口持续被 4093 刷新、无法自恢复。
  原「丢弃首次转换 + Delay_Us(20)」的稳定时间不足。
- **修复**：`adc_sampler_init` 上电后对 ch16/ch17 各预热 2 轮丢弃未稳定值；
  `adc_read_channel` 改为与官方 `Get_ADC_Average` 一致的「同通道连续 3 次转换、
  每次间隔 Delay_Ms(5)、取最后一次」，且不手动写 STATR 清 EOC
  （`ADC_ClearFlag` 整寄存器写 `~EOC` 会误置其他状态位）。
  连续 3 次复位实测均稳定在 `1831~1832 / 1540~1542`（8.0°C / 1240~1242 mV），
  NFR-1 复测平均 5.03 ms、最大 6.81 ms，NFR-2 偏差 ≤0.98%，NFR-4 20/20 通过。

### 案例 11：上位机温度符号位错位 + 长跑 ADC 满量程复发 + 串口助手可读性

- **现象**：板子长时间运行后再次出现 `T_raw=Vref_raw=4093`，上位机打印 `T=6137.6°C`；
  老师若直接用串口助手打开 COM3，看到的二进制帧全是"乱码"，无法直观读数。
- **定位**：① 抓真实帧的温度字段为 `C0 EF`，按无符号 `<H` 解是 `61376`（显示 6137.6°C），
  按固件发送的 `int16_t` 补码 `<h` 解是 `-4160`（-416.0°C）——`tools/terminal_tool.py`
  第 167、365 行把格式串写成 `<IIHHHhH`，有符号位错放到了 `vref_mv` 上，正确为 `<IIHHhHH`；
  ② `-416.0°C` 本身也是假数：`4093 × 3300 / 4096 = 3297 mV`，官方
  `TempSensor_Volt_To_Temper()` 为无上下限的线性外推，远超合理电压即炸出负几百摄氏度；
  ③ 官方 `EXAM/ADC/Internal_Temperature` 只采 ch16 且稳定在 1832，硬件无故障；
  上电预热只能压住冷启动首帧，长跑中基准受扰仍会复发 4093，而 8 点滑动平均会把坏值锁住 8 s。
- **修复**：
  1. 上位机两处格式串改为 `<IIHHhHH`，温度按有符号解析；
  2. `adc_read_channel` 3 次转换取**平均**；`adc_sampler_poll` 对 `raw ≥ 4085` 判无效拒绝入窗，
     保持序号与 1 s 节奏不断链、数据沿用有效窗口；连续 3 帧无效则重新执行 `adc_sampler_init()`
     重校准并预热，实现长跑自恢复；温度换算钳位至 `-40~125°C`；
  3. `main.c` 在 0x02 二进制帧之外每周期多输出一行纯 ASCII 文本
     `T= 10.0C Vref=1239mV period=1000ms seq=... state=0 PWM=300/300`，
     串口助手文本模式直接可读；文本不含 `0xAA55`，上位机自动忽略。
- **验证**：复位后 10 s / 5 s 监测稳定在 `T_raw=1819~1821 / Vref_raw=1538~1539`
  （10.0°C / 1239 mV），周期偏差 0.05%~0.09%、序号无断链；
  selftest 全过，NFR-1 最大 28.06 ms、NFR-4 20/20、30 条差错帧全拦截。

### 案例 12：冷启动 USART1 TC 首字节死等 + MRS/命令行共用 obj 混编

- **现象**：重新烧录后串口助手完全无输出（0 字节），但烧官方 `USART_Printf` 例程立刻打印三行横幅，
  OpenOCD 回读 Flash 也确认片内是 `CH32V307 Monitor Terminal` 最新固件；曾有 MRS 编译下载后出现
  `T=125.0°C Vref=0mV` 的异常读数。
- **定位**：① `Debug/debug.c` 的 `_write` 与 `User/uart_io.c` 的 `uart_send` 均按官方写法
  "先 `while(TC == RESET);` 再 `USART_SendData()`"。在某些冷启动/复位状态下 USART1 的 `STATR.TC`
  初值为 0 且此前未发送过任何字节，TC 永不置位，于是第一条启动横幅就永久卡死，主循环根本没开始；
  临时在进入 `main()` 时先执行一次官方 `USART_Printf_Init(115200)` 并发送打点后，固件立即全功能运行，
  证实并非硬件或烧录问题。② 工作区 `firmware/zuoye/obj/` 同时被 MRS 与命令行 Makefile 使用，
  MRS 会写入自己的 `.compile_c_flags` / `.sources_list` / `makefile`，与命令行增量编译混用会产出不一致的目标文件。
- **修复**：
  1. `_write` 与 `uart_send` 改为**先写 DR、再等 TC**，不依赖复位后 TC 初值，冷启动首字节不再死等；
  2. 命令行构建前执行 `make clean` 全量重编译（39 个源文件），再 `make flash`；
     避免与 MRS 混用同一 `obj/` 目录，若已在 MRS 中编译过，须先清理再走命令行。
- **验证**：全量重编译烧录后连续复位稳定打印 `CH32V307 Monitor Terminal v0.2.0` 与
  `T= 11.0C Vref=1227~1229mV`，序号连续、state=0；NFR-1 平均 4.57 ms / 最大 5.12 ms
  （较修复前 6.59 / 28.06 ms 明显改善），selftest 全过、30 条差错帧全拦截、NFR-4 20/20 通过。
