CC       := clang
CFLAGS   := -std=c11 -Wall -Wextra -Werror -O2 -g \
            -Icore -Iproto -Ithird_party/scpi/include -Idumper
SANFLAG  := -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS  := -lm

ARM_CC      := arm-none-eabi-gcc
ARM_OBJCOPY := arm-none-eabi-objcopy
ARM_SIZE    := arm-none-eabi-size
ARM_FLAGS   := -std=c11 -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard \
               -Os -ffunction-sections -fdata-sections -Wall -Wextra -Werror \
               -Icore -Iproto -Ithird_party/scpi/include -Idumper -Ibsp/at32f403a
ARM_LDFLAGS := -T bsp/at32f403a/el15_at32f403a.ld -nostdlib -nostartfiles \
               -Wl,--gc-sections -Wl,-Map=build/el15.map

CORE_SRCS := \
	third_party/scpi/scpi.c \
	third_party/scpi/scpi_ieee.c \
	third_party/scpi/scpi_line.c \
	core/el15_rx_ring.c \
	core/el15_safety.c \
	core/el15_ctrl.c \
	core/el15_profile.c \
	core/el15_disp_pwr.c \
	proto/el15_scpi.c

.PHONY: all test sim arm-dumper arm-fw clean

all: build/test_el15 build/el15_sim

build:
	mkdir -p build

build/test_el15: $(CORE_SRCS) tests/host/test_el15.c | build
	$(CC) $(CFLAGS) $(SANFLAG) $(CORE_SRCS) tests/host/test_el15.c -o $@ $(LDFLAGS)

build/el15_sim: $(CORE_SRCS) sim/el15_sim.c | build
	$(CC) $(CFLAGS) $(CORE_SRCS) sim/el15_sim.c -o $@ $(LDFLAGS)

test: build/test_el15
	./build/test_el15
	python3 tools/el15_backup.py --mock -o build/mock_backup

sim: build/el15_sim
	./build/el15_sim 5025

# Stage 0 minimal read-only flash dumper (linked at 0x08001000 -> .atk)
arm-dumper: | build
	$(ARM_CC) $(ARM_FLAGS) -ffreestanding $(ARM_LDFLAGS) \
		bsp/at32f403a/startup_at32f403a.c dumper/dumper_main.c \
		-o build/el15_dumper.elf
	$(ARM_SIZE) build/el15_dumper.elf
	$(ARM_OBJCOPY) -O binary build/el15_dumper.elf build/el15_dumper.bin
	python3 tools/atk_tool.py pack build/el15_dumper.bin -o build/el15_dumper.atk

# Complete bare-metal EL15 firmware (linked at 0x08001000 -> .atk)
arm-fw: | build
	$(ARM_CC) $(ARM_FLAGS) -D_EL15_BAREMETAL $(ARM_LDFLAGS) \
		bsp/at32f403a/startup_at32f403a.c app/el15_main.c $(CORE_SRCS) \
		-o build/el15_open.elf -lgcc -lc -lm
	$(ARM_SIZE) build/el15_open.elf
	$(ARM_OBJCOPY) -O binary build/el15_open.elf build/el15_open.bin
	python3 tools/atk_tool.py pack build/el15_open.bin -o build/el15_open.atk

clean:
	rm -rf build
