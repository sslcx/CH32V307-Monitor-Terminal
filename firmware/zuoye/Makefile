# CH32V307 多通道监测与记录终端 —— 命令行构建脚本
#
# 用途：不打开 MounRiver Studio 也能从零编译、烧录、查看资源占用，
#       满足 NFR-7「第三方按文档从零构建复现」与 NFR-5「ROM/RAM 占用表」。
#
# 依赖：MounRiver Studio 3 自带的 GNU RISC-V 工具链 / OpenOCD / make。
#       若安装位置不同，用 MRS_ROOT 覆盖，例如：
#         make MRS_ROOT="D:/your/MounRiver_Studio3/resources/app/resources/win32"
#
# 常用目标：
#   make            编译，生成 obj/terminal.elf/.hex/.bin/.lst/.map
#   make size        打印 ROM/RAM 占用
#   make flash       用 WCH-Link 私有通道烧录 hex 并复位运行（推荐）
#   make flash-ocd   用 OpenOCD 烧录 elf（读保护开启时会失败，仅备用）
#   make rpt-status  查询芯片读保护状态
#   make clean       清理 obj/

MRS_INSTALL ?= D:/yingyong/MRS/MounRiver_Studio3
MRS_ROOT ?= $(MRS_INSTALL)/resources/app/resources/win32

GCC_DIR := $(MRS_ROOT)/components/WCH/Toolchain/RISC-V Embedded GCC/bin
OCD_DIR := $(MRS_ROOT)/components/WCH/OpenOCD/OpenOCD/bin

CC      := "$(GCC_DIR)/riscv-none-embed-gcc.exe"
OBJCOPY := "$(GCC_DIR)/riscv-none-embed-objcopy.exe"
OBJDUMP := "$(GCC_DIR)/riscv-none-embed-objdump.exe"
SIZE    := "$(GCC_DIR)/riscv-none-embed-size.exe"
OPENOCD := "$(OCD_DIR)/openocd.exe"
OCD_CFG := "$(OCD_DIR)/wch-riscv.cfg"

TARGET := terminal
OUT    := obj
ELF    := $(OUT)/$(TARGET).elf
HEX    := $(OUT)/$(TARGET).hex
BIN    := $(OUT)/$(TARGET).bin
LST    := $(OUT)/$(TARGET).lst
MAP    := $(OUT)/$(TARGET).map

# 应用代码放在 User/ 下，与官方驱动库分开，便于报告里统计自研代码量
C_SOURCES := \
	Core/core_riscv.c \
	Debug/debug.c \
	$(wildcard User/*.c) \
	$(wildcard Peripheral/src/*.c)

S_SOURCES := Startup/startup_ch32v30x_D8C.S

INCLUDES := -IUser -ICore -IDebug -IPeripheral/inc -IStartup

# 与 MRS 工程 .cproject 保持一致：rv32imacxw / ilp32 / -Os / gnu99 /
# -ffunction-sections -fdata-sections / newlib-nano / --gc-sections
COMMON := -march=rv32imacxw -mabi=ilp32 -Os -std=gnu99 \
	-ffunction-sections -fdata-sections -fno-common -fsigned-char \
	-fmessage-length=0 $(INCLUDES)

AFLAGS := $(COMMON) -x assembler-with-cpp
CFLAGS := $(COMMON)

LDFLAGS := -T Ld/Link.ld -nostartfiles \
	--specs=nano.specs --specs=nosys.specs \
	-Xlinker --gc-sections -Wl,-Map=$(MAP) -lm

OBJECTS := $(addprefix $(OUT)/,$(C_SOURCES:.c=.o)) \
           $(addprefix $(OUT)/,$(S_SOURCES:.S=.o))

.PHONY: all size flash erase reset clean

all: $(HEX) $(BIN) $(LST)
	@echo "---- 资源占用 (text=ROM, data+bss=RAM) ----"
	@$(SIZE) $(ELF)

$(OUT)/%.o: %.c
	@mkdir -p $(dir $@)
	@echo "CC  $<"
	@$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/%.o: %.S
	@mkdir -p $(dir $@)
	@echo "AS  $<"
	@$(CC) $(AFLAGS) -c $< -o $@

$(ELF): $(OBJECTS)
	@echo "LD  $@"
	@$(CC) $(COMMON) $(OBJECTS) $(LDFLAGS) -o $@

$(HEX): $(ELF)
	@$(OBJCOPY) -O ihex $(ELF) $(HEX)

$(BIN): $(ELF)
	@$(OBJCOPY) -O binary $(ELF) $(BIN)

$(LST): $(ELF)
	@$(OBJDUMP) -d -C $(ELF) > $(LST)

size: $(ELF)
	@$(SIZE) $(ELF)
	@$(SIZE) -A -d $(ELF)

PYTHON   ?= python
TOOLS    := $(abspath ../../tools)

flash: $(HEX)
	@$(PYTHON) "$(TOOLS)/mrs_flash.py" --hex "$(abspath $(HEX))" --mrs-root "$(MRS_INSTALL)"

rpt-status:
	@$(PYTHON) "$(TOOLS)/mrs_flash.py" --status --mrs-root "$(MRS_INSTALL)"

flash-ocd: $(ELF)
	@echo "烧录 $(ELF) (OpenOCD) ..."
	@cd $(OCD_DIR) && $(OPENOCD) -f wch-riscv.cfg \
		-c "program \"$(abspath $(ELF))\" verify reset" \
		-c "shutdown"

erase:
	@cd $(OCD_DIR) && $(OPENOCD) -f wch-riscv.cfg \
		-c "init; halt; flash erase_sector 0 0 last; shutdown"

reset:
	@cd $(OCD_DIR) && $(OPENOCD) -f wch-riscv.cfg \
		-c "init; reset run; shutdown"

clean:
	@rm -rf $(OUT)
	@echo "已清理 $(OUT)/"
