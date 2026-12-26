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
| **Analog Load Drive (`DAC`)** | `PA4` (`DAC_OUT1`), `PA5` (`DAC_OUT2`) | Both DAC channels enabled; `DMA2_Channel1` (`IRQ 56`) feeds `DAC_D12R1` (`0x40007408`) (`0x08009AA2..0x08009B18`, `0x08019350..0x080193D4`). |
| **Load / Sense Control GPIOs** | `PA1` (`0x0002` out, init LOW), `PA2` (`0x0004` out, init LOW), `PB9` (`0x0200` in) | `PA1` checked in `EXINT3` ISR (`0x080013C8`) to include `AIN3` (**4-wire remote sense**); `PA2` toggled in CC setpoint path `0x08009B34..0x08009B98` (exact circuit role of `PA2`/`PB9` **implied** — verify on hardware). |
| **On-Chip `ADC2`** | `PA6` (`ADC2_IN6`, analog mode `3`) | Self-test `>= 100` (`0x080167A0..0x080168E0`) — **implied** NTC / aux rail monitor (exact net **unverified**). |
| **`TMR1` PWM** | `PA9` (`0x0200`), `PA10` (`0x0400`) | 250 Hz / 100-step PWM, `IRQ 27` (`0x08003288..0x080033EC`) — **implied** fan/LED PWM (exact net **unverified**). |
| **`TMR2` PWM** | `PB3` (`0x0008`, remapped) | 100 Hz / 100-step PWM (`0x0800975C..0x08009838`) — **implied** buzzer/LED (exact net **unverified**). |
| **Other GPIOs** | `PE1` (`0x0002` out, init LOW @ `0x080146CC`), `PB8` (`0x0100` in pull-up @ `0x080193F6`) | Exact board nets **unverified** until hardware trace. |
| **9-Button Keypad (`EXINT`)** | **Verified Flash tables** (`v2_seg1.bin:0x08019914..0x0801994B`, loop `0x080087F4..0x08008830`, `EXINT` mask `0xFD03`): `key[0]=PE15`, `key[1]=PE14`, `key[2]=PB11`, `key[3]=PE13`, `key[4]=PB10`, `key[5]=PB0`, `key[6]=PE12`, `key[7]=PB1`, `key[8]=PD8` | Active-low `EXINT` ISRs verified at `0x080012B4..0x080013F0`. Exact silkscreen label (`RUN/STOP`, `MODE`, arrows, `OK`, `MENU`, `EXIT`) per `key[0..8]` **unverified** until live key-press test on hardware. |
| **Watchdog (`WDT`)** | `0x40003000` | Standard AT32 `WDT` (`0xCCCC` / `0x5555` / `0xAAAA`) (`0x08019220..0x08019270`). |
