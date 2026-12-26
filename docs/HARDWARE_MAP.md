# Alientek EL15 — Static Peripheral & IRQ Map (`v2_seg1.bin`)

Extracted from official `atk_el15_v1.8.atk` (pair 2, `v2_seg1.bin` linked at `0x08001000`, `v2_seg2.bin` linked at `0x08020000`).

> [!IMPORTANT]
> This map is derived strictly from static literal-pool and vector-table analysis of `v2_seg1.bin`. Exact GPIO pin-to-net assignments (especially MOSFET gate enable, `LTD2220` / `SC1641` buses, and LCD pins) **must** be verified with a full disassembly (`arm-none-eabi-objdump` / Ghidra) and confirmed on hardware before energizing the power stage.

## 1. Confirmed MCU Fingerprint

| Property | Value | Evidence |
| --- | --- | --- |
| **Vendor / Family** | **Artery Technology AT32F403A** | USB VID `0x2E3C`, `USART6/UART7/UART8` at `0x40016000..0x40016800` (unique to AT32F403A/407 vs STM32F103) |
| **Core** | ARM Cortex-M4F (hardware FPU) | `FPU_CPACR` (`0xE000ED88`) enabled in `SystemInit` |
| **Vector Table** | 97 entries (16 core + 81 IRQs), `0x184` bytes | `SCB->VTOR = 0x08001000` |
| **SRAM** | 224 KB expanded mode (AT32 EOPB0) | Initial `MSP = 0x2002E9F0` (`v1`: `0x2002ECB8`) |
| **Flash** | ≥512 KB (`0x08000000..0x0807FFFF`) | `seg1` `0x08001000..0x0801A16C`, `seg2` `0x08020000..0x08061284` |
| **Package** | LQFP100 (or ≥64-pin w/ full GPIOE) | `GPIOE` (`0x40011800`) heavily referenced |
| **Bootloader** | `0x08000000..0x08000FFF` (4 KB) | Must remain untouched during flashing |

## 2. Active On-Chip Peripherals (`v2_seg1.bin` & `v2_seg2.bin`)

| Peripheral | Base Address | Verification & Role |
| --- | --- | --- |
| `CRM` | `0x40021000` | Verified (`v2_seg1` @ `0x0800166C` et al.): Clock & reset management |
| `FLASH` | `0x40022000` | Verified (`v2_seg1` @ `0x080068AC`..`0x08006D38`, keys `0x45670123`/`0xCDEF89AB`): NV storage |
| `XMC` (FSMC) | `0xA0000000` (`CTRL`), `0x60000000` (`CMD`), `0x60020000` (`DATA`) | **Verified by disassembly** (`v2_seg1` @ `0x080092C0`..`0x08009758`, `v2_seg2` @ `0x0805F10C`): **8-bit 8080 parallel LCD bus** (NOT SPI/I2C) driving an **ST7789V** (`0x04` RDDID, `0x2A` CASET `0x23..0xCC` = 170 px w/ +35 offset, `0x2B` RASET `0x00..0x13F` = 320 px, `0x2C` RAMWR, `0xE1` gamma `0xF0...`, `0x11` SLPOUT + 120 ms delay, `0x29` DISPON) |
| `DMA1` / `DMA2` | `0x40020000` / `0x40020400` | Verified (`v2_seg1` @ `0x08004540`, `IRQ 56 DMA2_Channel1`): DMA transfers (exact channel assignments unverified until full disassembly) |
| `GPIOA..GPIOE` | `0x40010800..0x40011800` | Verified (`v2_seg1` @ `0x080194E0`..`0x080194F0`): Pin I/O (exact pin-to-net mapping unverified until full disassembly) |
| `IOMUX` / `EXINT` | `0x40010000` / `0x40010400` | Verified (`v2_seg1` @ `0x08007868`, `0x080061F0`): Pin remapping & external interrupts |
| `DAC` | `0x40007400` | Verified (`v2_seg1` @ `0x0800420C`..`0x08004448`): On-chip DAC (implied load setpoint drive) |
| `ADC2` | `0x40012800` | Verified (`v2_seg1` @ `0x080074E4`, `0x08016790`): On-chip ADC2 (exact channel assignments unverified) |
| `TMR1` | `0x40012C00` | Verified (`v2_seg1` @ `0x080016A4`, `IRQ 27/28`): Timer 1 (exact role unverified) |
| `TMR3` | `0x40000400` | **Verified by disassembly** (`v2_seg1` @ `0x080093D4`..`0x08009404`): LCD backlight PWM (`level 1..10`, `duty = level*9 + 10`) |
| `TMR5` / `TMR7` / `TMR13` / `TMR14` | `0x40000C00` / `0x40001400` / `0x40001C00` / `0x40002000` | Verified (`v2_seg1` literal pools & IRQs `44/45/50`): Hardware timers (exact roles unverified) |
| `USART1` | `0x40013800` | Verified (`v2_seg1` @ `0x080017AC`, `0x08008B54`, `IRQ 37`): External BT module AT-command UART |
| `UART5` | `0x40005000` | Verified (`v2_seg1` @ `0x08019144`): UART5 (exact role unverified) |
| `USBD` | `0x40005C00` | Verified (`v2_seg1` literal pool + `IRQ 20` + live DFU HID `2E3C:5745`): USB-C Full-Speed Device |
| `WDT` | `0x40003000` | Verified (`v2_seg1` @ `0x0801922C`..`0x08019270`): Independent hardware watchdog |

> **Bus Note (Verified):** Zero literal-pool references to `SPI1..4` (`0x40013000`, `0x40003800`, `0x40003C00`, `0x40013C00`) or `I2C1..2` (`0x40005400`, `0x40005800`) exist in `v2_seg1.bin` or `v2_seg2.bin` (bit-banged GPIO SPI/I2C for external ICs like `LTD2220`/`SC1641` remains **unverified** until GPIO pin disassembly).

## 3. Implemented IRQs (`v2_seg1.bin`)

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
AT+RESET        Reset Bluetooth module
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
