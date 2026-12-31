LFS_FLAGS := -DLFS_NO_MALLOC -DLFS_NO_DEBUG -DLFS_NO_WARN -DLFS_NO_ERROR -DLFS_NO_ASSERT
SCPI_FLAGS := -DscpiCHAN_MAX=2 -DscpiERR_DEPTH_MAX=16
ATK_PROTO ?= 1
EL15_PERF ?= 0
FEAT_FLAGS := -DEL15_ENABLE_ATK_PROTO=$(ATK_PROTO) -DEL15_ENABLE_PERF=$(EL15_PERF)

CC       := clang
CFLAGS   := -std=c11 -Wall -Wextra -Werror -O2 -g $(LFS_FLAGS) $(SCPI_FLAGS) $(FEAT_FLAGS) \
            -Icore -Iproto -Iui -Ithird_party/scpi/include -Ithird_party/littlefs -Ithird_party/graphing/include -Idumper
SANFLAG  := -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS  := -lm

ARM_CC      := arm-none-eabi-gcc
ARM_OBJCOPY := arm-none-eabi-objcopy
ARM_SIZE    := arm-none-eabi-size
ARM_FLAGS   := -std=c11 -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard \
               -ffreestanding -Os -ffunction-sections -fdata-sections -fno-inline-small-functions \
               -DgraphMAX_CH=2U -DgraphNO_PAD_AUTO -DgraphNO_HLINES -DgraphNO_DASH $(LFS_FLAGS) $(SCPI_FLAGS) $(FEAT_FLAGS) \
               -Wall -Wextra -Werror \
               -Ibsp/at32f403a/inc_freestanding -Ibsp/at32f403a \
               -Icore -Iproto -Iui -Ithird_party/scpi/include -Ithird_party/littlefs -Ithird_party/graphing/include -Idumper
ARM_LDFLAGS := -T bsp/at32f403a/el15_at32f403a.ld -nostdlib -nostartfiles \
               -Wl,--gc-sections

CORE_SRCS := \
	third_party/scpi/scpi.c \
	third_party/scpi/scpi_ieee.c \
	third_party/scpi/scpi_line.c \
	third_party/littlefs/lfs.c \
	third_party/littlefs/lfs_util.c \
	third_party/graphing/src/graph_ring.c \
	third_party/graphing/src/graph_view.c \
	third_party/graphing/src/graph_draw.c \
	core/el15_rx_ring.c \
	core/el15_safety.c \
	core/el15_ctrl.c \
	core/el15_profile.c \
	core/el15_disp_pwr.c \
	core/el15_hist.c \
	core/el15_adc_drv.c \
	core/el15_cal.c \
	core/el15_tran.c \
	core/el15_storage.c \
	core/el15_sess_log.c \
	core/el15_perf.c \
	core/el15_ota.c \
	core/el15_help.c \
	ui/el15_gfx_strip.c \
	ui/el15_plot_ctrl.c \
	ui/el15_ui.c \
	proto/el15_atk_proto.c \
	proto/el15_scpi.c

.PHONY: all test bench sim web-pack arm-dumper arm-fw arm-all clean

all: build/test_el15 build/el15_sim

build:
	mkdir -p build

build/el15_libc_host.o: bsp/at32f403a/el15_libc_min.c | build
	$(CC) $(CFLAGS) $(SANFLAG) -DEL15_HOST_TEST_LIBC -c $< -o $@

build/test_el15: $(CORE_SRCS) tests/host/test_el15.c build/el15_libc_host.o | build
	$(CC) $(CFLAGS) $(SANFLAG) $(CORE_SRCS) tests/host/test_el15.c build/el15_libc_host.o -o $@ $(LDFLAGS)

build/el15_bench: $(CORE_SRCS) tests/host/bench_el15.c | build
	$(CC) $(CFLAGS) $(CORE_SRCS) tests/host/bench_el15.c -o $@ $(LDFLAGS)

build/el15_sim: $(CORE_SRCS) sim/el15_sim.c | build
	$(CC) $(CFLAGS) $(CORE_SRCS) sim/el15_sim.c -o $@ $(LDFLAGS)

test: build/test_el15 build/el15_sim
	./build/test_el15
	python3 tools/el15_backup.py --mock -o build/mock_backup
	python3 tools/test_web_e2e.py

web-pack: | build
	python3 tools/el15_web_upload.py --pack-only build/el15_console.html.gz web/console.html

bench: build/el15_bench
	./build/el15_bench "HEAD"

sim: build/el15_sim
	./build/el15_sim 5025

# Stage 0 minimal read-only flash dumper (linked at 0x08001000 -> .atk)
arm-dumper: | build
	$(ARM_CC) $(ARM_FLAGS) $(ARM_LDFLAGS) -Wl,-Map=build/el15_dumper.map \
		bsp/at32f403a/startup_at32f403a.c \
		bsp/at32f403a/el15_bsp_clk.c \
		bsp/at32f403a/el15_usbd_cdc.c \
		dumper/dumper_main.c \
		-o build/el15_dumper.elf
	$(ARM_SIZE) build/el15_dumper.elf
	$(ARM_OBJCOPY) -O binary build/el15_dumper.elf build/el15_dumper.bin
	python3 tools/atk_tool.py pack build/el15_dumper.bin -o build/el15_dumper.atk

ARM_NOLTO_SRCS := \
	bsp/at32f403a/startup_at32f403a.c \
	bsp/at32f403a/el15_flash_nzw.c \
	bsp/at32f403a/el15_libc_min.c

ARM_LTO_SRCS := \
	bsp/at32f403a/el15_bsp_clk.c \
	bsp/at32f403a/el15_bsp_io.c \
	bsp/at32f403a/el15_usbd_cdc.c \
	bsp/at32f403a/el15_lcd_xmc.c \
	app/el15_main.c $(CORE_SRCS)

# Complete bare-metal EL15 firmware (zero heap, fits in 124 KiB ZW Flash -> .atk)
# Guardrail A1: startup, RAMFUNC flash, and libc_min are compiled non-LTO so compiler-synthesized
# memcpy/memset calls, Default_Handler naked asm, .isr_vector/.el15_hdr, and .ramfunc stay exact.
arm-fw: | build
	mkdir -p build/arm_obj_atk$(ATK_PROTO)
	for f in $(ARM_NOLTO_SRCS); do \
		$(ARM_CC) $(ARM_FLAGS) -c $$f -o build/arm_obj_atk$(ATK_PROTO)/$$(basename $$f .c).o || exit 1; \
	done
	$(ARM_CC) $(ARM_FLAGS) -flto=auto -flto-partition=one -fno-jump-tables $(ARM_LDFLAGS) -Wl,-Map=build/el15_open.map \
		build/arm_obj_atk$(ATK_PROTO)/*.o \
		$(ARM_LTO_SRCS) \
		-o build/el15_open.elf -lgcc
	$(ARM_SIZE) build/el15_open.elf
	$(ARM_OBJCOPY) -O binary build/el15_open.elf build/el15_open.bin
	python3 tools/atk_tool.py pack build/el15_open.bin -o build/el15_open.atk

arm-all: arm-dumper arm-fw

clean:
	rm -rf build
