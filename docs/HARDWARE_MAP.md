# Alientek EL15 — Hardware Peripheral, Pinout & IRQ Map

Verified from stock `atk_el15_v1.8.atk` disassembly (`v2_seg1.bin` @ `0x08001000`, `v2_seg2.bin` @ `0x08020000`) and live hardware bring-up across two **EL15 HW 2.0** boards (`JD9853` `0x985300` and `ST7789V` `0x858552`).

> [!NOTE]
> **Hardware Revision Scope:** Every HW 2.0 peripheral, GPIO pin, LCD controller, ADC/DAC channel, fan/buzzer timer, and protection path below is live-verified on physical HW 2.0 silicon. **HW 1.x (`SC1641` ADC)** SPI4 Mode 3 support is verified from `v1_seg1.bin` disassembly and host unit tests, but has not yet been tested on physical HW 1.x hardware.

## 1. Confirmed MCU Fingerprint

| Property | Value | Evidence |
| --- | --- | --- |
| **Vendor / Family** | **Artery Technology `AT32F403AVGT7`** | USB VID `0x2E3C`, `USART6/UART7/UART8` @ `0x40016000..0x40016800`, Bank 2 NV Sector `501` (`0x080FA800`) |
| **Core & Clocks** | ARM Cortex-M4F (FPU enabled), `HEXT = 8 MHz`, `PLL ×30 = 240 MHz`, `HCLK = 240 MHz`, `PCLK2 = 120 MHz`, `PCLK1 = 30 MHz` | `FPU_CPACR` (`0xE000ED88`), `v2_seg2:0x080398FC..0x08039988`, live HW 2.0 |
| **Vector Table** | 97 entries (16 core + 81 IRQs), `0x184` bytes | `SCB->VTOR = 0x08001000` |
| **SRAM** | `224 KiB` expanded mode (`EOPB0 = 0xFE`: `128 KiB` ZW / `224 KiB` SRAM) | Live Stage 0 option-byte dump & initial `MSP = 0x2002E9F0` |
| **Flash** | **`1,024 KiB`** (`0x08000000..0x080FFFFF`, `2 KiB` sectors; `128 KiB` ZW / `896 KiB` NZW) | Live `0x1FFFF7E0 = 1024 KiB`, `v2_seg1:0x08006B6A` |
| **USB-C Input** | Strictly **`5 V ⎓ 2 A`** nominal (`4.75–5.25 V`), no USB-PD negotiation | *EL15 User Manual V1.3* Table 1.0 (PDF p. 4) |
| **Package** | LQFP100 (`GPIOA..GPIOE`) | Full `GPIOD`/`GPIOE` XMC + `SPI4` pins (`PE2..PE10`) |
| **Protected Regions** | `0x08000000..0x08000FFF` (`4 KiB` Stage-1 boot stub) and **`0x080AF000..0x080FFFFF`** (`324 KiB`: OEM NV `0x080AF000`, real `36 KiB` USB-HID DFU bootloader `0x080C8000..0x080D0FFF`, OEM calibration `0x080FA800`/`0x080FB000`, unit identity Sector `511` `0x080FF800`) | Live Stage 0 `1,024 KiB` dumps; verified empty NZW LittleFS window is **`0x08062000..0x080ADFFF` (`304 KiB`)** |

## 2. Active On-Chip Peripherals

| Peripheral | Base Address | Verification & Role |
| --- | --- | --- |
| `CRM` | `0x40021000` | Verified live + disassembly: `HEXT 8 MHz → PLL ×30 = 240 MHz`, `HICK48 + ACC` SOF calibration for USB-CDC |
| `FLASH` | `0x40022000` | Verified live + disassembly (keys `0x45670123`/`0xCDEF89AB`): `.ramfunc` NZW LittleFS & SRAM OTA commit |
| `XMC` (FSMC) | `0xA0000000` (`CTRL`), `0x60000000` (`CMD`), `0x60020000` (`DATA`) | Verified live on both HW 2.0 LCDs: **8-bit 8080 parallel LCD bus** auto-detecting **JD9853** (`0x985300`: `0x36 = 0x60`, no `0x21 INVON`, `Y + 35`) vs **ST7789V** (`0x858552`: `0x36 = 0x70`, `0x21 INVON`, `Y + 35`). Requires `IOMUX_REMAP6[27] = 1` (`XMC_NADV_GMUX`) so `PB7` remains free for `USART1_RX`. |
| `GPIOA..GPIOE` | `0x40010800..0x40011800` | Verified live + disassembly: XMC LCD (`PD0/1/4/5/7/12/14/15`, `PE7..10`, `PC8` RST, `PC9` BL), `SPI4` (`PE2..6`), `USART1` (`PB6/7`, `PB8` BT status), `DAC` (`PA4/5`), `PA1` dual-bank current enable (`AIN3` Bank 2), `PA2` CC (`0`)/CV (`1`) analog loop mux, `PE1` analog front-end power rail enable, `PA9` (`TMR1_CH2` fan PWM), `PA10` (`TMR1_CH3` buzzer), `PB3` (`TMR2_CH2` aux PWM), `PB9` reverse-polarity sense input, and all 9 keypad pins: `K0=PE15 (⚙ Gear/DFU)`, `K1=PE14 (▲ Up)`, `K2=PB11 (⌂ Home)`, `K3=PE13 (◀ Left)`, `K4=PB10 (OK)`, `K5=PB0 (▶ Right)`, `K6=PE12 (↩ Back)`, `K7=PB1 (▼ Down)`, `K8=PD8 (⏻ Power)`. |
| `IOMUX` / `EXINT` | `0x40010000` / `0x40010400` | Verified live: `IOMUX_REMAP4` (`TMR1_GMUX=1`, `TMR2_GMUX=1`, `TMR3_GMUX=3`), `IOMUX_REMAP5` (`USART1_GMUX=1`), `IOMUX_REMAP6` (`SWJTAG_GMUX=2`, `XMC_NADV_GMUX=1`). |
| `DAC` | `0x40007400` | Verified live + disassembly: Composite ~16-bit DAC (`DAC_CTRL = 0x00010001`): `PA4` (`DAC_OUT1` coarse `200..4000`) + `PA5` (`DAC_OUT2` inverting fine vernier `200..4000`, center `2000`, gain `cal[0] ≈ -18.9`). **Hard-OFF:** `PA1=0, PA2=0, DAC_D12RD (0x40007420) = 0x0FFF0000` (`DAC1=0, DAC2=4095`). Factory 13-float DAC cal in Sector `502` (`0x080FB000`, Key `9`, `52 B`); `1.20 A` Bank-1/Bank-2 handover (`PA1`). |
| `ADC2` | `0x40012800` | Verified live: `ADC2_IN6` (`PA6`) 4× oversampled 12-bit heatsink NTC (`10 kΩ`, `B = 3950`, `3.3 V` pull-up, `2.500 V` `VREF+`). |
| `TMR1` | `0x40012C00` | Verified live: **`4.0 kHz` (`DIV=599, PR=99`, `250 µs` period)** PWM Mode B active-low + `BRK.OEN`. `CH2` (`PA9`) = cooling fan PWM (`0%` = `157.1 mA` → `100%` = `266.3 mA`); `CH3` (`PA10`) = `4.0 kHz` piezo buzzer (`duty = level * 3`, `0..12%`). |
| `TMR2` | `0x40000000` | Verified live + disassembly: `CH2` (`PB3`, `100 Hz`, PWM Mode B active-low) = secondary load-power proportional PWM (`0` when Load OFF). |
| `TMR3` | `0x40000400` | Verified live: `CH4` (`PC9`, `IOMUX_REMAP4[11:8]=3`, `1 kHz`) = LCD backlight PWM (`level 1..10`, `duty = level*9 + 10`). |
| `TMR5` | `0x40000C00` | Verified live in open firmware (`IRQ 50`): `10 µs` hardware timer ISR driving dynamic `TRANsient` pulses (`0.1–500 Hz` `CONT`/`PULS`/`TOGG`). |
| `SPI4` | `0x40004000` | Verified live: `PE2` `SCK`, `PE4` `CS`, `PE5` `MISO`, `PE6` `MOSI`, `PE3` `DRDY`. **HW 2.x `LTD2220` (ADS1220-compat) uses SPI Mode 1 (`CPOL=0, CPHA=1`)**; HW 1.x `SC1641` (AD7793-compat) uses SPI Mode 3. Factory 3-point piecewise-linear cal in OEM Sector `501` (`0x080FA800`: Key `1` = 2W V, Key `3` = 4W V, Key `5` = Bank 1 I, Key `6` = Bank 2 I). |
| `USART1` | `0x40013800` | Verified live: Remapped to `PB6` (`TX`) / `PB7` (`RX`) (`USART1_GMUX`), **`115200` bps 8N1**, `IRQ 37` — internal dual-mode BLE (`FFF0`) + Classic SPP module. |
| `USBD` | `0x40005C00` | Verified live: USB-C Full-Speed Device (`IRQ 20`) — USB-CDC SCPI (`1209:E115`) in open firmware; USB-HID (`2E3C:5745`) in stock DFU bootloader. |
| `WDT` | `0x40003000` | Verified live: Independent hardware watchdog (`0xCCCC` / `0x5555` / `0xAAAA`), health-gated on control and sampler heartbeats. |
| `DMA1` / `DMA2` / `TMR7` / `TMR13` / `TMR14` | `0x40020000..` | Present in stock `v2_seg1.bin` (`DMA2_Channel1` feeds `DAC` in stock firmware); unused in open firmware (which drives composite `DAC` directly from `200 Hz` loop and `TMR5` ISR). |

> **Bus Note:** `SPI1/2/3`, `I2C1/2/3`, and `UART5` are not clocked in stock or open firmware (see [DECOMPILED_FIRMWARE.md](DECOMPILED_FIRMWARE.md) §4).

## 3. Stock Firmware IRQs (`v2_seg1.bin`)

| IRQ # | AT32F403A Name | Handler Address | Offset in `v2_seg1.bin` |
| --- | --- | --- | --- |
| 6 | `EXINT0` | `0x080012B5` | `0x002B4` |
| 7 | `EXINT1` | `0x08001371` | `0x00370` |
| 9 | `EXINT3` | `0x08001385` | `0x00384` |
| 20 | `USBFS_L_CAN1_RX0` | `0x080017B9` | `0x007B8` |
| 23 | `EXINT9_5` | `0x080013E1` | `0x003E0` |
| 27 | `TMR1_OVF_TMR10` | `0x08001679` | `0x00678` |
| 28 | `TMR1_TRG_HALL_TMR11` | `0x080016AD` | `0x006AC` |
| 37 | `USART1` | `0x08001725` | `0x00724` |
| 40 | `EXINT15_10` | `0x080012C7` | `0x002C6` |
| 44 | `TMR8_OVF_TMR13` | `0x080016CD` | `0x006CC` |
| 45 | `TMR8_TRG_HALL_TMR14` | `0x080016E9` | `0x006E8` |
| 50 | `TMR5` | `0x080016B5` | `0x006B4` |
| 56 | `DMA2_Channel1` | `0x08001299` | `0x00298` |

## 4. Bluetooth Module AT Command Set (`v2_seg1.bin`)

```text
AT+CBN          Query BLE name
AT+CBSW         Query BLE switch
AT+RESET        Reset Bluetooth module (applies updated broadcast name immediately)
AT+SBN%s_BLE    Set BLE advertising name
AT+SBSW%c       Enable/disable BLE
AT+SSN%s_SPP    Set Classic BT SPP name
AT+SSSW%c       Enable/disable Classic BT SPP
AT+SLED0        Disable BT status LED
AT+SPR0         Disable pairing prompt / set mode
```

## 5. External Chip Fault Strings (`v2_seg2.bin`)
- `LTD2220 Fault`
- `SC1641 Fault`
- `ADC Fault`
- `NTC Fault`
- `Reverse Protection Fault!`
- `Calibration Required` / `Initial self-calibration`
