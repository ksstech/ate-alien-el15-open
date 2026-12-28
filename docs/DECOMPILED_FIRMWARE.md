# Alientek EL15 — Verified Firmware Disassembly Reference (`atk_el15_v1.8.atk`)

**Source binary:** Official `EL15 DC Electronic Load.zip` (dated `2026-08-19`), `firmware/atk_el15_v1.8.atk` (742,376 B, build date `2026-08-13`), decoded with repeating 4-byte XOR key `A0 63 D0 3C` and disassembled with `arm-none-eabi-objdump` (binutils 2.47).  
**Local disassembly dumps (scratch):** `v1_seg1.asm` (41,774 lines), `v2_seg1.asm` (40,958 lines), `v2_seg2.asm` (85,606 lines).

---

## 1. Dual-Build `.atk` Structure — SOLVED (`HW 1.x` vs `HW 2.x`)

`atk_el15_v1.8.atk` contains **two complete firmware builds** (NOT an obfuscated junk block + 1 firmware as `rssdev10/el15/el15-app/src/hid_flash.rs` assumed):

| Pair | File Offsets | Decoded Size | Primary 24-bit ADC on `SPI4` | Vector Differences |
| --- | --- | --- | --- | --- |
| **Pair 1 (`v1`)** — **HW 1.x** | `0x00000` (`seg1`), `0x19965` (`seg2`) | 104,792 B + 267,884 B | **`SC1641`** (AD7793-compat): `v1_seg1` @ `0x0800142C..0x0800147C` sends `0xFF×4` reset, reads status `0x40`, reg `0x08` | `IRQ 9 (EXINT3)` unused; **`IRQ 54 (TMR6_DAC)`** = `0x08001649` |
| **Pair 2 (`v2`)** — **HW 2.x** | `0x5AFDE` (`seg1`), `0x74157` (`seg2`) | 102,764 B + 266,884 B | **`LTD2220`** (ADS1220-compat): `v2_seg1` @ `0x08001400..0x0800151C` sends `0x10` (`RDATA`), `0x20\|(reg<<2)\|(len-1)` (`RREG`) | **`IRQ 9 (EXINT3 = PE3 DRDY)`** = `0x08001385`; `IRQ 54` unused |

---

## 2. Verified MCU, Flash Geometry & NV Calibration Storage

- **MCU:** **Artery Technology `AT32F403AVGT7`** (100-pin LQFP, ARM Cortex-M4F w/ FPU, **1,024 KB Flash** in two 512 KB banks, **224 KB expanded SRAM**).
  - **FPU:** `SCB->CPACR` (`0xE000ED88`) enabled in `SystemInit` (`v2_seg1` @ `0x08001620..0x08001628`).
  - **Vector table:** 97 entries (16 core + 81 IRQs, `0x184` B); `SCB->VTOR = 0x08001000` (`v2_seg1` @ `0x0800165E..0x08001664`).
  - **SRAM:** `v1` MSP = `0x2002ECB8`, `v2` MSP = `0x2002E9F0` (>190 KB → AT32 224 KB `EOPB0` mode).
  - **1 MB Dual-Bank Flash Proof:**
    - `v2_seg1` @ `0x08006B66..0x08006B98`: `sub r2, r0, #0x08000000; cmp r2, #0x80000` (512 KB Bank 1 / Bank 2 split).
    - `v2_seg1` @ `0x08006B22`: `sector_index << 11` (**2 KB per sector**).
    - `v2_seg1` @ `0x08002B3A`: **`sector #501` (`0x1F5`)** passed to NV Flash helper `0x08006B0E` → **`0x08000000 + 501 × 2048 = 0x080FA800` (Bank 2)**!
    - **CRITICAL P1/P2 SAFETY:** Factory calibration and user settings reside in **Bank 2 (`0x080FA800..0x080FFFFF`)**. Stage 0 backup **MUST** read the full **1,024 KB** (`0x08000000..0x080FFFFF`), and custom firmware must NEVER erase Bank 2 NV sectors!

---

## 3. Verified Clock Tree (`v2_seg2` @ `0x080398FC..0x08039988`, `v2_seg1` @ `0x08016570..0x08016614`)

| Clock | Verified Value | Proof |
| --- | --- | --- |
| `HEXT` | **8 MHz** | Literal `0x007A1200` (`8,000,000`) at `0x08016600`; enabled at `0x08039918` |
| `LICK` | ~40 kHz | Enabled at `0x08039904` (`CRM_CLOCK_SOURCE_LICK = 4`) |
| `PLL` | **240 MHz** | `crm_pll_config(HEXT=1, MULT=29 [0x1D => ×30], GT72M=1)` at `0x08039938..0x0803993E` + `0x08003F58` |
| `HCLK` (AHB) | **240 MHz** | `crm_ahb_div_set(0)` (`/1`) at `0x08039954` |
| `PCLK2` (APB2) | **120 MHz** | `crm_apb2_div_set(4)` (`/2`) at `0x0803995A` |
| `PCLK1` (APB1) | **30 MHz** | `crm_apb1_div_set(6)` (`/8`) at `0x08039960` |

---

## 4. Complete List of Clocked Peripherals (`crm_periph_clock_enable` @ `0x08003F08`)

Every single peripheral enabled in `v2_seg1` + `v2_seg2`:
- **AHB:** `DMA1`, `DMA2`, `XMC`
- **APB2:** `IOMUX`, `GPIOA`, `GPIOB`, `GPIOC`, `GPIOD`, `GPIOE`, `ADC2`, `TMR1`, `USART1`
- **APB1:** `TMR2`, `TMR3`, `TMR5`, `TMR7`, `TMR13`, `TMR14`, `SPI4`, `PWC`, `DAC`
- **NOT clocked in app:** `SPI1/2/3`, `I2C1/2/3`, `USART2/3/6`, `UART4/5/7/8`, `ADC1/3`, `USBFS` *(note: `IRQ 20` @ `0x080017B8` jumps to `usbd_irq_handler` @ `0x080391A4` in `v2_seg2.bin`, proving the USB device stack is linked in `seg2`, though `USBFS` clock enable is not active in normal run mode)*.

---

## 5. Verified Pinout & Peripheral Mapping (`v2_seg1.bin`)

| Subsystem | Port / Pins | Config & Verified Disassembly Address |
| --- | --- | --- |
| **LCD Data (8-bit XMC)** | `PD14` (`D0`), `PD15` (`D1`), `PD0` (`D2`), `PD1` (`D3`), `PE7..PE10` (`D4..D7`) | MUX push-pull (`0x0801961E..0x08019652`) |
| **LCD Control (XMC)** | `PD4` (`NOE/RD`), `PD5` (`NWE/WR`), `PD7` (`NE1/CS`), `PD12` (`A17/RS/DC`) | `CMD=0x60000000`, `DATA=0x60020000`; write timing `aset=2, dset=2`, read `aset=8, dset=38` (`0x08019656..0x080197B6`) |
| **LCD Reset** | `PC8` (`0x0100`) | Output push-pull (`0x08019664..0x08019676`) |
| **LCD Backlight** | `PC9` (`0x0200`) | `TMR3_CH4` remapped (`0x24080403`), 1 kHz PWM, 100 steps, `duty = lvl*9 + 10` (`0x08019682..0x080196E0`, `0x080093D4`) |
| **LCD Controller** | **ST7789-class** (170×320, +35 col offset) | `0x04` RDDID, `0x2A` `35..204`, `0x2B` `0..319`, `0x2C` RAMWR, `0xE1` gamma, `0x11` + 120 ms, `0x29` (`0x080092C0..0x08009758`) |
| **24-bit ADC (`SPI4`)** | `PE2` (`SCK`), `PE4` (`CS` GPIO out), `PE5` (`MISO`), `PE6` (`MOSI`), `PE3` (`DRDY` `EXINT3`) | SPI Mode 3 (`CPOL=1, CPHA=1`), max `10 MHz` (`0x08009DC8..0x08009EC0`, `0x08009D2C..0x08009D8C`). `v2` = `LTD2220` (`ADS1220` compat, `Reg0..3 = 0x81, 0x14, 0x00, 0x02` = **40 SPS Turbo**, cycles `AIN1/AIN2` + `AIN3` when `PA1!=0` @ `0x08001384..0x080013DC`). `v1` = `SC1641` (`AD7793` compat). |
| **Bluetooth UART (`USART1`)** | `PB6` (`TX`), `PB7` (`RX`) | Remapped via `USART1_GMUX` (`0x2C100401`), **`115200` bps 8N1**, `IRQ 37` prio `(2,1)` (`0x080194F4..0x080195B8`). AT cmds: `AT+CBN`, `AT+CBSW`, `AT+RESET`, `AT+SBN%s_BLE`, `AT+SBSW%c`, `AT+SSN%s_SPP`, `AT+SSSW%c`, `AT+SLED0`, `AT+SPR0`. |
| **Analog Load Drive (`DAC`)** | `PA4` (`DAC_OUT1` coarse), `PA5` (`DAC_OUT2` inverting fine vernier) | **Verified by disassembly** (`v2_seg1:0x08003754..0x0800392A`, `0x0800984C..0x08009B22`): `DAC_CTRL = 0x00010001` (both channels + output buffers enabled, direct write). Composite ~16-bit DAC: `DAC1` (`200..4000`, `330` low / `3360` high cal), `DAC2` (`200..4000`, centered at `2000`, gain `cal[0] ≈ -18.9` counts/coarse-count). **P1 HARD-OFF (`0x080098C8`):** `PA1=0, PA2=0, DAC_D12RD (0x40007420) = 0x0FFF0000` (`DAC1=0, DAC2=4095`). Factory 13-float DAC cal stored in **Sector `502` (`0x080FB000`, Key `9`, `52 B`)** loaded at `0x080043C0`. Closed-loop vernier trim (`v2_seg2:0x0802A94C` CC ±`3 mA`/`0.3 mA`, `0x0802AB54` CV ±`4 mV`/`0.5 mV` every `200 ms`). |
| **Load / Sense Control GPIOs** | `PA1` (Bank-2 enable), `PA2` (`CC/CV` loop mux), `PB9` (reverse-polarity sense) | **Verified by disassembly** (`v2_seg1:0x0800984C..0x08009BF0`, `0x08009C2C`, `v2_seg2:0x0802AAC2..0x0802AAF4`): `PA1 = 0` for single-bank CC (`I <= 1.20 A`, `0x3F99999A`), `PA1 = 1` for dual-bank CC (`I > 1.20 A`) and all CV; when `PA1 = 1`, `EXINT3` reads `AIN3` (`0xB0`) and sums `I_total = I_bank1 (Sec 501 Key 5) + I_bank2 (Sec 501 Key 6)`. `PA2 = 0` for CC (`CR/CP/BATT/DCR`), `PA2 = 1` for CV. **`PB9`:** `V_meas > 1.0 V && PB9 == 0` trips Reverse Protection Fault (`code 6`). |
| **On-Chip `ADC2`** | `PA6` (`ADC2_IN6`, analog mode `3`) | **Verified on live HW 2.0 silicon** (`v2_seg1:0x08007458..0x080074FC`, `0x08016790`): 4× oversampled 12-bit heatsink NTC (`10 kΩ`, `B = 3950`, `3.3 V` pull-up, `2.500 V` `VREF+`). |
| **`TMR1` PWM** | `PA9` (`CH2` fan), `PA10` (`CH3` buzzer) | **Verified on live HW 2.0 silicon** (`v2_seg1:0x08003290..0x08003460`, `0x08006210`): `PA9` (`25 kHz`, PWM Mode B active-low + `BRK.OEN`) = cooling fan PWM; `PA10` = buzzer. |
| **`TMR2` PWM** | `PB3` (`CH2`, remapped) | **Verified by disassembly** (`v2_seg1:0x08004186..0x080041A8`, `0x0800975C..0x08009848`): `100 Hz` load-power proportional PWM (`15 + (P_W / 150) * 100`, `0` when Load OFF). |
| **Other GPIOs** | `PE1` (analog front-end rail enable), `PB8` (BT connection status input) | **Verified on live HW 2.0 silicon + disassembly** (`v2_seg1:0x08008A68`, `0x080146CC`). |
| **9-Button Keypad (`EXINT`)** | **Verified Flash tables** (`v2_seg1.bin:0x08019914..0x0801994B`, loop `0x080087F4..0x08008830`, `EXINT` mask `0xFD03`): `key[0]=PE15`, `key[1]=PE14`, `key[2]=PB11`, `key[3]=PE13`, `key[4]=PB10`, `key[5]=PB0`, `key[6]=PE12`, `key[7]=PB1`, `key[8]=PD8` | Active-low `EXINT` ISRs verified at `0x080012B4..0x080013F0`. Exact silkscreen label (`RUN/STOP`, `MODE`, arrows, `OK`, `MENU`, `EXIT`) per `key[0..8]` **unverified** until live key-press test on hardware. |
| **Watchdog (`WDT`)** | `0x40003000` | Standard AT32 `WDT` (`0xCCCC` / `0x5555` / `0xAAAA`) (`0x08019220..0x08019270`). |
