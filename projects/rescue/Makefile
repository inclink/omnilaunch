# Runs inside a copy of Hekate (build.sh). Its flags, only the parts this needs.
CC := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
OUT := build/prisma$(ON)
VPATH = bootloader bootloader/gfx bootloader/libs/fatfs $(wildcard bdk/ bdk/*/ bdk/*/*/)
OBJS := start exception_handlers main toggle heap gfx \
	bpmp ccplex clock di i2c irq timer mc sdram minerva smmu gpio pinmux pmc se tsec uart fuse kfuse \
	sdmmc sdmmc_driver emmc sd bq24193 max17050 max7762x max77620-rtc hw_init btn util dirlist ianos ini \
	lz lz4 blz diskio ff ffunicode ffsystem elfload elfreloc_arm
OBJS := $(OBJS:%=$(OUT)/%.o)
DEFS := -DPRISMA_ON=$(ON) -DIPL_LOAD_ADDR=0x40008000 -DBL_MAGIC=0x4D535250 -DBDK_MALLOC_NO_DEFRAG \
	-DGFX_INC='"../bootloader/gfx/gfx.h"' -DFFCFG_INC='"../bootloader/libs/fatfs/ffconf.h"'
ARCH := -march=armv4t -mtune=arm7tdmi -mthumb -mthumb-interwork -Wall -Wno-array-bounds -Wno-stringop-overread -Wno-stringop-overflow
CFLAGS := $(ARCH) -O2 -nostdlib -ffunction-sections -fdata-sections -fomit-frame-pointer -fno-inline -std=gnu11 $(DEFS) -Ibdk
LDFLAGS := $(ARCH) -nostartfiles -Wl,--nmagic,--gc-sections -Xlinker --defsym=IPL_LOAD_ADDR=0x40008000

$(OUT)/prisma.bin: $(OUT)/prisma.elf
	$(OBJCOPY) -S -O binary $< $@
$(OUT)/prisma.elf: $(OBJS)
	$(CC) $(LDFLAGS) -T bootloader/link.ld $^ -lgcc -o $@
$(OUT)/%.o: %.c | $(OUT)
	$(CC) $(CFLAGS) -include stdint.h -c $< -o $@
$(OUT)/%.o: %.S | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT):
	mkdir -p $@
