# Alientek EL15 — Step-by-Step Conversion Guide (macOS, Linux & Windows)

This guide walks a first-time user from an unmodified stock **Alientek EL15** DC electronic load to running **`ate-alien-el15-open` (`v0.4.0`)** with native **SCPI over USB-C** (single cable for power and control) and **SCPI over Bluetooth**.

Every command, address, and expected response in this document is verified against the source files in this repository and validated end-to-end on physical **EL15 HW 2.0** hardware (both `JD9853` and `ST7789V` LCD variants). Follow the steps **in exact order**. Do not skip **Phase 3 (Mandatory Flash Backup)**.

---

## Read This First — Safety & Current Status (P1)

> [!CAUTION]
> **Electrical Safety Rules (Before You Touch Any Cable):**
> 1. **Disconnect all test leads, batteries, and power supplies** from the EL15 red/black banana terminals and the 4-wire XT30 remote-sense port before starting (or verify the load supply is OFF and terminals measure `0 V`).
> 2. **Power the EL15 only from a standard 5 V USB-C port (`5 V ⎓ 2 A`, `4.75–5.25 V`).** The EL15 has no USB-PD negotiation ([docs/RESEARCH.md](RESEARCH.md#L14)).
> 3. **Never unplug the USB-C cable while Flash erase or write is in progress.**

> [!IMPORTANT]
> **Current Firmware Scope (`v0.4.0`):**
> - **Working and live-verified on two independent EL15 HW 2.0 units (`JD9853` `0x985300` & `ST7789V` `0x858552`):** Stage 0 `1,024 KiB` Flash backup, OEM Sector `511` real hardware version (`HW 2.0`) and factory serial in `*IDN?` and `DIAG`, color LCD auto-detect, high-legibility 18-screen Focus-Ring UI (`Md10x16` minimum font, `Lg14x24` / `XL 18×30` hero numerals, 4-decimal auto-ranging current `0.0000A -> 10.000A`, unified `◀/▶` step + `OK` save + `↩` cancel inline stepper across all discrete list options, 7-row scrollable `SYSTEM` with `Auto Timer` + 9 boot screens `MAIN..LIST`, 7-row zero-duplication SCPI Help, non-blocking strip-sliced phase-locked `200.0 Hz` rendering `P4-RT-01` + `E4`, including `TRAN` & `LIST` screens with bidirectional inline `STEP #` stepper, `0.05..86400.00 s` exact integer dwell, `STATE`/`CHECK` hero `PLOT`/`PROTECT` shortcuts, live active-step tracking, per-step `OxP` conflict badges, active timer display on `LOAD`/`BATT`/`TRAN`, `MODE` scrollbar, and automatic SCPI↔UI mode sync), 9-button keypad, factory-calibrated voltmeter and dual-bank ammeter (OEM Sector `501`, adaptive `1200/2000 SPS` MUX-settle discard, live-verified `4W` XT30 Kelvin sense), active load regulation (`CC` single/dual-bank `1.20 A` handover, `CV`, `CR`, `CP`, `BATT`, 2-step `DCR` pulse, `93 W` sustained thermal soak with automatic fan ramp `0 → 3`) using composite `PA4/PA5` coarse + inverting fine vernier DAC (OEM Sector `502`), live-verified `TRACe:*` waveform export, `TRANsient:*` (`10/100/500 Hz` `CONT`/`PULS`/`TOGG`) pulse mode, `LIST:*` `1..16`-step mixed-mode sequences & `SOURce:TIMer` auto-stop, `SYST:POW:ECO` guarded `__WFI()` idle sleep & progressive fan soft-start, live `OVP`/`OCP`/`OPP`/`UVP`/`PB9` protection trips (`0x0FFF0000` hard-OFF), heatsink NTC temperature, `4 kHz` cooling fan PWM (`PA9`) and piezo buzzer (`PA10`), `304 KiB` LittleFS persistent settings, 8 profiles, `/cfg/seq.bin` `TRAN`/`LIST` persistence, P1-safe RAM-buffered session logging (`G-07`), LittleFS-hosted WebBLE console (`/web/app.gz`, `SYST:WEB:*`), USB-C CDC SCPI, Bluetooth (`BLE FFF0` + Classic `SPP`) SCPI + optional `atk-xtool` compatibility, on-device Context & SCPI Help, and hands-free SCPI OTA ([README.md](../README.md#L9-L13)).
> - **Pending:** Full `150 W` thermal soak test (verified up to `93 W` on `100 W` PSU channel).
> - **Hardware Revision Note:** `v0.4.0` is live-verified on **HW 2.0 (`LTD2220` ADC)**. **HW 1.x (`SC1641` ADC)** auto-detection is implemented from verified disassembly ([docs/DECOMPILED_FIRMWARE.md](DECOMPILED_FIRMWARE.md#L10-L15)) and host unit tests, but is **unverified on physical HW 1.x silicon**.

> [!TIP]
> **Can You Break (Brick) Your EL15 or Go Back to Stock?**
> The open firmware **never** erases the `4 KiB` Stage-1 boot stub (`0x08000000..0x08000FFF`), the real `36 KiB` stock USB-HID DFU bootloader (`0x080C8000..0x080D0FFF`), or your unit's factory calibration (`0x080FA800` Sector `501`, `0x080FB000` Sector `502`, `0x080FF800` Sector `511`) ([bsp/at32f403a/el15_flash_nzw.h](../bsp/at32f403a/el15_flash_nzw.h#L4-L10)). Holding the **`⚙` (Gear)** button while plugging in USB-C always returns the unit to stock DFU mode, where you can re-flash open firmware or restore official Alientek stock firmware at any time ([Phase 7](#phase-7--how-to-revert-to-stock-alientek-firmware-anytime)).

---

## Plain-English Glossary

| Term | Simple Meaning |
| --- | --- |
| **DFU** | *Device Firmware Upgrade* — the factory recovery mode built into the EL15 (`USB VID:PID 2E3C:5745`). Used for Stage 0 backup, first install, recovery, and returning to stock. |
| **`.bin` vs `.atk`** | `.bin` is the raw ARM firmware image (used for OTA updates). `.atk` is the same image wrapped in Alientek's 13-byte header + 4-byte XOR container (used for stock DFU flashing) ([tools/atk_tool.py](../tools/atk_tool.py#L1-L18)). |
| **USB-CDC** | A standard USB virtual serial port (`1209:E115`) that appears automatically on macOS (`/dev/cu.usbmodem*`), Linux (`/dev/ttyACM*`), and Windows 10/11 (`COMx`, built-in `usbser.sys`) with no custom driver ([bsp/at32f403a/el15_usbd_cdc.c](../bsp/at32f403a/el15_usbd_cdc.c#L44-L53)). |
| **SCPI** | *Standard Commands for Programmable Instruments* — plain text commands such as `*IDN?` or `MEAS:VOLT?` sent over USB-CDC or Bluetooth ([docs/scpi/command-reference.md](scpi/command-reference.md)). |
| **OTA** | *Over-The-Air / Over-The-Wire Update* — updating open firmware over USB-CDC SCPI without unplugging cables or holding the DFU button ([tools/el15_ota.py](../tools/el15_ota.py)). |
| **SHA-256** | A unique digital fingerprint of a file. If two backups produce the exact same SHA-256 fingerprint, the reads are bit-for-bit identical. |
| **LittleFS** | A small power-loss-safe filesystem stored in a verified empty `304 KiB` Flash region (`0x08062000..0x080ADFFF`) for settings, 8 profiles, logs, and OTA staging ([bsp/at32f403a/el15_flash_nzw.h](../bsp/at32f403a/el15_flash_nzw.h#L20-L23)). |

---

## Phase 0 — What You Need

### Hardware
1. **Alientek EL15** DC Electronic Load (all load and sense leads disconnected or supply OFF).
2. **USB-C data cable** connected directly to a computer USB port.
   - **Important:** Do not use a charge-only USB-C cable. If the computer does not detect the EL15 in DFU mode, swap the cable first.
3. **Host computer running macOS, Linux, or Windows 10/11.**
   - **OS Verification Status:**
     - **macOS:** End-to-end build, DFU flash, Stage 0 double-read backup, SCPI, and OTA **live-verified** on two physical HW 2.0 units (zero `pip` dependencies).
     - **Linux:** Uses the same POSIX `termios` + `libhidapi` paths ([tools/el15_backup.py](../tools/el15_backup.py#L159-L225), [tools/el15_ota.py](../tools/el15_ota.py#L38-L78), [tools/el15_flash.py](../tools/el15_flash.py#L90-L163)); code-verified, physical Linux desktop run **unverified** (direct Linux USB OTA + SCPI live-verified on Raspberry Pi 5).
     - **Windows 10/11:** Native `pyserial` + `hidapi` support is implemented in [tools/el15_flash.py](../tools/el15_flash.py#L165-L174), [tools/el15_backup.py](../tools/el15_backup.py#L227-L282), and [tools/el15_ota.py](../tools/el15_ota.py#L80-L111); physical Windows host run is **unverified**.

### Software Tools

Install the ARM cross-compiler, host C compiler (for building from source), Python 3, and HID/serial libraries.

#### macOS (Homebrew)
```bash
xcode-select --install          # Provides clang, make, and git
brew install arm-none-eabi-gcc hidapi python
```

#### Ubuntu / Debian Linux
```bash
sudo apt update
sudo apt install -y git make clang gcc-arm-none-eabi binutils-arm-none-eabi \
                    python3 libhidapi-hidraw0 libhidapi-dev
```

*(Recommended — Linux USB permissions without `sudo`)*:
```bash
sudo tee /etc/udev/rules.d/99-alientek-el15.rules <<'EOF'
# Alientek EL15 Stock USB-HID DFU (2E3C:5745)
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="2e3c", ATTRS{idProduct}=="5745", MODE="0666"
SUBSYSTEM=="usb",    ATTRS{idVendor}=="2e3c", ATTRS{idProduct}=="5745", MODE="0666"
# Alientek EL15 Open Firmware USB-CDC (1209:E115)
SUBSYSTEM=="tty",    ATTRS{idVendor}=="1209", ATTRS{idProduct}=="e115", MODE="0666"
EOF
sudo udevadm control --reload-rules
sudo udevadm trigger
```
Also add your user to the `dialout` group (`sudo usermod -aG dialout "$USER"`), then log out and log back in.

#### Windows 10 / 11 (PowerShell)
1. **Install Python 3, Git, and the ARM GCC toolchain** (run PowerShell):
   ```powershell
   winget install -e --id Python.Python.3.12
   winget install -e --id Git.Git
   winget install -e --id Arm.GnuArmEmbeddedToolchain
   ```
   *(Close and reopen PowerShell after installation so `PATH` updates.)*
2. **Install the two Python USB/serial packages** required on Windows:
   ```powershell
   py -m pip install --upgrade hidapi pyserial
   ```
3. *(Optional — only needed to build firmware or run `make test` from source on Windows)*:
   - Install **MSYS2** (`winget install -e --id MSYS2.MSYS2`), open the **MSYS2 UCRT64** shell, and run:
     ```bash
     pacman -S --needed make mingw-w64-ucrt-x86_64-clang
     ```
   - Alternatively, build inside **WSL2 Ubuntu** (using the Linux commands above) and run the Python flashing/backup/OTA scripts directly from native Windows PowerShell against the built files in `build\`.
   - **No custom USB driver is needed on Windows 10/11:** Stock DFU (`2E3C:5745`) uses the built-in Windows HID driver, and Open Firmware / Stage 0 Dumper (`1209:E115`) uses the built-in `usbser.sys` USB-CDC driver.

#### Verify Your Installed Tools
- **macOS / Linux:**
  ```bash
  clang --version
  arm-none-eabi-gcc --version
  python3 --version
  ```
- **Windows (PowerShell):**
  ```powershell
  py --version
  arm-none-eabi-gcc --version
  py -c "import hid, serial; print('hidapi + pyserial OK')"
  ```
Every command above must succeed without errors before you continue.

---

## Phase 1 — Build and Self-Test on Your Computer (No EL15 Connected Yet)

Do all compilation and automated self-tests **before** connecting the EL15.

1. Open a terminal (**macOS/Linux** shell, **MSYS2 UCRT64**, or **WSL2** on Windows) and enter the repository directory:
   ```bash
   cd /path/to/ate-alien-el15-open
   ```
2. *(Optional)* If you want a custom owner label or Bluetooth advertising name, copy the example credentials file (gitignored and private on your machine):
   ```bash
   cp core/credentials.example.h core/credentials.h
   ```
   Edit `core/credentials.h` if desired, or skip this step to use the default name (`EL15`) ([core/credentials.example.h](../core/credentials.example.h#L1-L15)).
3. Build and run all host safety, SCPI, UI, LittleFS, OTA, and mock-backup tests:
   ```bash
   make clean
   make all
   make test
   ```
   **What you should see:**
   - All `22` C test suites pass (`23` with `EL15_PERF=1`) under AddressSanitizer and UndefinedBehaviorSanitizer (`ASan/UBSan`), plus `tools/test_web_e2e.py` passes.
   - The mock backup prints: `Verified mock backup saved to build/mock_backup:` with `Flash: 1024 KB, SRAM: 224 KB` ([Makefile](../Makefile#L68-L71)).
4. Cross-compile both the **Stage 0 Flash Dumper** and the **Open Firmware** (or download pre-built checksummed `arm-gnu-toolchain-14.2.rel1` binaries from [GitHub Releases](https://github.com/ksstech/ate-alien-el15-open/releases)):
   ```bash
   make arm-all
   ```

   **What you should see** (pinned CI `arm-gnu-toolchain-14.2.rel1`, zero compiler/linker warnings):
   - `build/el15_dumper.atk` — tiny read-only Stage 0 Flash dumper (`3,524 B` raw / `3,537 B` `.atk`, `63` chunks).
   - `build/el15_open.bin` — raw open firmware binary (`124,924 B` / `122.0 KiB` CI `14.2.rel1`, or `124,552 B` local GCC `16.2`; fits inside the `124 KiB` Zero-Wait Flash slot with `2,052 B` / `2.00 KiB` free) ([Makefile](../Makefile#L110-L121)).
   - `build/el15_open.atk` — `.atk`-wrapped open firmware for initial DFU install (`124,937 B`, `2,231` chunks).
5. Verify that both `.atk` images build valid DFU frames (no hardware touched):
   - **macOS / Linux:**
     ```bash
     python3 tools/el15_flash.py flash build/el15_dumper.atk --dry-run
     python3 tools/el15_flash.py flash build/el15_open.atk --dry-run
     ```
   - **Windows (PowerShell):**
     ```powershell
     py tools\el15_flash.py flash build\el15_dumper.atk --dry-run
     py tools\el15_flash.py flash build\el15_open.atk --dry-run
     ```
   **What you should see:** Both commands end with:
   ```text
   [dry-run] All DFU frames built and checksum-verified successfully.
   ```

> **Note on `atk-xtool` compatibility:** By default, `make arm-all` builds with `ATK_PROTO=1` so the stock Alientek Bluetooth mobile app (`atk-xtool`) still works alongside SCPI. To exclude it and save ~`1.8 KiB` of Flash, build with `make arm-fw ATK_PROTO=0` ([Makefile](../Makefile#L3-L5)).

---

## Phase 2 — Put the EL15 Into Stock DFU Mode and Probe It

1. Verify that **no energized wires or batteries** are connected to the EL15 front terminals or XT30 port.
2. Put the EL15 into **Stock DFU Mode** using either method:
   - **Method A (Hardware button — works in every state, even recovery):**
     1. Unplug the USB-C cable from the EL15.
     2. Press and **hold** the **`⚙` (Gear)** button on the front panel.
     3. While holding **`⚙`**, plug the USB-C cable from your computer into the EL15.
     4. Wait 2 seconds, then release **`⚙`**.
   - **Method B (From stock firmware menu):**
     1. Plug in USB-C normally.
     2. Open **`Settings → Others → DFU`** on the EL15 ([docs/RESEARCH.md](RESEARCH.md#L138-L140)).
3. Confirm that your computer sees the DFU USB-HID device (`VID=2E3C`, `PID=5745`):
   - **macOS:**
     ```bash
     ioreg -p IOUSB -w0 -l | grep -B2 -A6 "ATK-PTEL15"
     ```
   - **Linux:**
     ```bash
     lsusb | grep -i 2e3c:5745
     ```
   - **Windows (PowerShell):**
     ```powershell
     Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VID_2E3C&PID_5745' } | Format-Table Status, FriendlyName, InstanceId -AutoSize
     ```
   If nothing appears, check your USB-C cable (must be a data cable) and retry **Method A**.
4. Probe the EL15 bootloader over USB-HID:
   - **macOS / Linux:** `python3 tools/el15_flash.py probe`
   - **Windows (PowerShell):** `py tools\el15_flash.py probe`

   **What you should see** (example from an EL15 HW 2.0 unit):
   ```text
   DF 10 response (21 bytes payload): df 10 00 15 07 03 14 01 ...
   Device ID: 07 03 14 01
   ```
   - Write down your **4-byte `Device ID`**:
     - `07 03 14 00` or `07 03 14 01` → **HW 2.0** (`0x14 = 20 / 10 = 2.0`, `LTD2220` ADC).
     - `07 03 0a 00` or `07 03 0a 01` → **HW 1.0** (`0x0A = 10 / 10 = 1.0`, `SC1641` ADC).
   - You do **not** need to edit any files for your HW byte: `tools/el15_flash.py` reads your unit's `Device ID` from `DF 10` and automatically adapts the `.atk` segment header during flashing ([tools/el15_flash.py](../tools/el15_flash.py#L258-L276)).

---

## Phase 3 — MANDATORY Stage 0 Full Flash Backup

> [!WARNING]
> **Do not skip this phase.** Every EL15 has unique factory ADC and DAC calibration curves stored in Flash sectors `501` (`0x080FA800`) and `502` (`0x080FB000`), plus unit identity in sector `511` (`0x080FF800`) ([docs/HARDWARE_MAP.md](HARDWARE_MAP.md#L19)). Always archive a **double-read SHA-256 verified** backup before flashing any application firmware.

### Step 3.1 — Flash the Read-Only Stage 0 Dumper

The stock bootloader has no read command. `build/el15_dumper.atk` is a tiny (`~3.5 KiB`), strictly **read-only** image (it contains zero Flash erase/write code and keeps the load output OFF) that reads your chip's Flash over USB-CDC ([dumper/dumper_main.c](../dumper/dumper_main.c#L1-L10)).

1. With the EL15 still in DFU mode from Phase 2, run:
   - **macOS / Linux:** `python3 tools/el15_flash.py flash build/el15_dumper.atk`
   - **Windows (PowerShell):** `py tools\el15_flash.py flash build\el15_dumper.atk`
2. Wait until it prints `Verify status: 0x00 (0x00/0x90 = OK)` and `Done.` (takes about 2–3 seconds).
3. The EL15 reboots automatically into the dumper.
   - **Normal behavior:** The EL15 **screen stays dark/blank** while the Stage 0 dumper runs. The dumper intentionally omits the LCD driver so it stays tiny and read-only.

### Step 3.2 — Find the EL15 USB-CDC Serial Port

Wait 2 seconds after the reboot, then locate the new USB serial port (`VID=1209`, `PID=E115`, default serial `EL150001` in dumper, per-unit factory serial in open FW — [bsp/at32f403a/el15_usbd_cdc.c](../bsp/at32f403a/el15_usbd_cdc.c#L79-L81)):

- **macOS:**
  ```bash
  ls /dev/cu.usbmodem*
  # Example: /dev/cu.usbmodemEL1500011
  EL15_PORT=/dev/cu.usbmodemEL1500011
  ```
- **Linux:**
  ```bash
  ls /dev/ttyACM*
  # Example: /dev/ttyACM0
  EL15_PORT=/dev/ttyACM0
  ```
- **Windows (PowerShell):**
  ```powershell
  Get-CimInstance Win32_SerialPort | Where-Object { $_.PNPDeviceID -match 'VID_1209&PID_E115' } | Select-Object DeviceID, Description
  # Example: COM4
  $EL15_PORT = "COM4"
  ```
  *(You can also check **Device Manager → Ports (COM & LPT) → USB Serial Device (COMx)**.)*

### Step 3.3 — Capture Pass 1 and Pass 2 Backups

Run the backup **twice** into two separate folders so you can prove both reads are 100% identical with zero USB bit errors:

- **macOS / Linux:**
  ```bash
  python3 tools/el15_backup.py -p "$EL15_PORT" -o backup_el15/pass1
  python3 tools/el15_backup.py -p "$EL15_PORT" -o backup_el15/pass2
  ```
- **Windows (PowerShell):**
  ```powershell
  py tools\el15_backup.py -p $EL15_PORT -o backup_el15\pass1
  py tools\el15_backup.py -p $EL15_PORT -o backup_el15\pass2
  ```

**What you should see** for each run ([tools/el15_backup.py](../tools/el15_backup.py#L321-L325)):
```text
Verified LIVE backup saved to backup_el15/pass1:
  Flash: 1024 KB, SRAM: 224 KB, UID: <24 hex chars>
  bootloader_4k.bin  0x08000000 (  4,096 B) sha256=...
  option_bytes.bin   0x1FFFF800 (     64 B) sha256=...
  upper_flash.bin    0x08020000 (917,504 B) sha256=...
```

Check that `Flash:` reports `1024 KB` and `SRAM:` reports `224 KB`.

### Step 3.4 — Verify Bit-for-Bit Match and Archive Safely

1. Compare both manifests (empty output = identical!):
   - **macOS / Linux:**
     ```bash
     diff -u backup_el15/pass1/manifest.json backup_el15/pass2/manifest.json
     ```
   - **Windows (PowerShell):**
     ```powershell
     Compare-Object (Get-Content backup_el15\pass1\manifest.json) (Get-Content backup_el15\pass2\manifest.json)
     ```
2. Double-check the binary files directly:
   - **macOS:** `shasum -a 256 backup_el15/pass1/*.bin backup_el15/pass2/*.bin`
   - **Linux:** `sha256sum backup_el15/pass1/*.bin backup_el15/pass2/*.bin`
   - **Windows (PowerShell):**
     ```powershell
     Get-FileHash -Algorithm SHA256 backup_el15\pass1\*.bin, backup_el15\pass2\*.bin | Format-Table Hash, Path -AutoSize
     ```
   Confirm that `bootloader_4k.bin`, `option_bytes.bin`, and `upper_flash.bin` have identical SHA-256 hashes in `pass1` and `pass2`.
3. **Copy `backup_el15/` to safe off-machine storage** (cloud backup, NAS, or USB drive).
   - Never commit `backup_el15/` to git (it contains your unit's unique UID and calibration; `.gitignore` already ignores `backup_el15/`).

> **Honest Technical Note:** Flashing `el15_dumper.atk` over DFU replaces stock `seg1` (`0x08001000..`) with the dumper, while keeping `0x08000000..0x08000FFF` (`4 KiB` boot stub) and `0x08020000..0x080FFFFF` (stock `seg2`, `36 KiB` DFU bootloader, OEM NV, and factory calibration) completely untouched. Stock `seg1` is standard across units of the same hardware revision and is always available in Alientek's official `atk_el15_v1.8.atk` package ([docs/ARCHITECTURE.md](ARCHITECTURE.md#L199-L201)).

---

## Phase 4 — Flash the Open Firmware (First-Time Install)

1. Re-enter **Stock DFU Mode** using the hardware button:
   1. Unplug the USB-C cable from the EL15.
   2. Press and **hold** the **`⚙` (Gear)** button.
   3. While holding **`⚙`**, plug the USB-C cable back in.
   4. Wait 2 seconds, then release **`⚙`**.
2. Confirm the EL15 is in DFU mode:
   - **macOS / Linux:** `python3 tools/el15_flash.py probe`
   - **Windows (PowerShell):** `py tools\el15_flash.py probe`
   You must see `DF 10 response` and your `Device ID` again (note: Gear-button DFU entry may report byte 3 as `00`, e.g. `07 03 14 00` — this is normal and handled automatically).
3. Flash the full open firmware (`build/el15_open.atk`):
   - **macOS / Linux:** `python3 tools/el15_flash.py flash build/el15_open.atk`
   - **Windows (PowerShell):** `py tools\el15_flash.py flash build\el15_open.atk`

   **What you should see:**
   - Header accepted (`AF 11`), Flash erased (`AF 12`), progress counter climbing to `100.0%` (`2,231` chunks, takes about 15–20 seconds), commit (`AF 14`), and `Verify status: 0x00 (0x00/0x90 = OK)` + `Done.`.
   - **Do not unplug USB-C until `Done.` appears.**
4. **Wait 4–5 seconds** as the EL15 reboots automatically.
   - **Why 4–5 seconds on first boot?** On the very first boot of a newly converted unit, the firmware automatically formats the verified-empty `304 KiB` LittleFS partition (`0x08062000..0x080ADFFF`) before enumerating USB-CDC. Subsequent boots take `< 1 s`.
   - **What you should see on the EL15 LCD:**
     - The color IPS screen lights up cleanly in landscape orientation on the **`MAIN / STANDBY`** screen (`IDLE`, `USB`, `BLE`, `2W`, `OFF`, heatsink temperature, passive voltmeter `0.000 V`, `PROF ◀ P0: DEFAULT CC ▶`, and bottom `OxP 62V 12.5A 153W 85°C` summary).
     - The cooling fan stays **OFF** at idle.
     - Factory calibration and unit identity are loaded read-only from sectors `501` (`0x080FA800`), `502` (`0x080FB000`), and `511` (`0x080FF800`) ([app/el15_main.c](../app/el15_main.c#L1900-L1918)).

---

## Phase 5 — Verify the Converted EL15

### Step 5.1 — Quick On-Device Button Check

The EL15 has **9 physical buttons** (non-touch screen) ([docs/GUI_MENU.md](GUI_MENU.md#L4-L11)):

| Button | Short Press | Long Press (`>= 1.0 s`) |
| --- | --- | --- |
| **`⚙` (Gear)** | Open / close `MENU` (`2 × 4` tile grid) | Open **2-page Context Help** for the highlighted item (on Page 2, press `OK` for the **9-category SCPI Help Matrix**) |
| **`⌂` (Home)** | Return to active operating screen (`MAIN`/`LOAD`/`BATT`/`DCR`/`TRAN`/`LIST`) | Turn display backlight OFF immediately (any key wakes) |
| **`↩` (Back)** | Go 1 level up / cancel edit popover / exit `GRAPHS` pause | — |
| **`⏻` (Power)** | Emergency Load OFF (from any screen) / Load ON (`LOAD`/`BATT`) | Lock / unlock front-panel keypad (`LCK`) |
| **`▲ ▼ ◀ ▶`** | Move the **2 px cyan Focus Ring** / change digits or pan graphs (hold to auto-repeat) | — |
| **`OK`** | Open selected menu or Digit-Edit Popover / accept & save to Flash | On `LIST` `STEP #` card (Load OFF): cycle step mode (`CC → CV → CR → CP`) |

Try these two quick checks on the EL15:
1. Press **`⚙`** → confirm the 8-tile `MENU` grid opens (`MODE`, `PROTECT`, `GRAPHS`, `PROFILES`, `SENSE`, `COMM`, `SYSTEM`, `DIAG`).
2. Hold **`⚙`** for 1.5 seconds → confirm the **Context Help** overlay opens. Press **`▶`** for Page 2, then press **`OK`** to browse the `3 × 3` **SCPI Help Matrix**. Press **`⌂`** to return home.

### Step 5.2 — Verify Native SCPI Over USB-C (Single Cable!)

1. Find the EL15 USB-CDC port (`1209:E115`):
   - **macOS:** `ls /dev/cu.usbmodem*` (e.g. `/dev/cu.usbmodemEL1500011`)
   - **Linux:** `ls /dev/ttyACM*` (e.g. `/dev/ttyACM0`)
   - **Windows (PowerShell):** `Get-CimInstance Win32_SerialPort | Where-Object { $_.PNPDeviceID -match 'VID_1209&PID_E115' } | Select-Object DeviceID, Description` (e.g. `COM4`)
2. Run this **cross-platform Python smoke test** (works on macOS, Linux, and Windows — pass your port as an argument):
   - **macOS / Linux:**
     ```bash
     python3 - /dev/cu.usbmodemEL1500011 <<'EOF'
     import sys, time
     port = sys.argv[1]
     cmds = ("*IDN?", "SYST:ERR?", "MEAS:VOLT?", "MEAS:CURR?", "SYST:MEAS:TEMP?", "DIAG:HW?", "SYST:HELP:TOP?")
     try:
         import os, select, termios
         fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
         a = termios.tcgetattr(fd); a[0]=a[1]=a[3]=0; a[2]=termios.CS8|termios.CREAD|termios.CLOCAL; a[4]=a[5]=termios.B115200
         termios.tcsetattr(fd, termios.TCSANOW, a)
         for c in cmds:
             os.write(fd, (c + "\n").encode("ascii"))
             buf, t0 = b"", time.time()
             while time.time() - t0 < 1.5 and b"\n" not in buf:
                 if select.select([fd], [], [], 0.05)[0]: buf += os.read(fd, 512)
             print(f"{c:<16} -> {buf.decode('ascii', 'replace').strip()}")
         os.close(fd)
     except ImportError:
         import serial
         with serial.Serial(port, 115200, timeout=1.5) as s:
             for c in cmds:
                 s.write((c + "\n").encode("ascii"))
                 print(f"{c:<16} -> {s.readline().decode('ascii', 'replace').strip()}")
     EOF
     ```
   - **Windows (PowerShell):**
     ```powershell
     py -c "import serial; cmds=('*IDN?','SYST:ERR?','MEAS:VOLT?','MEAS:CURR?','SYST:MEAS:TEMP?','DIAG:HW?','SYST:HELP:TOP?'); s=serial.Serial('COM4',115200,timeout=1.5); [print(f'{c:<16} -> {s.readline().decode(errors=\"replace\").strip()}') for c in cmds if s.write((c+'\n').encode())]; s.close()"
     ```
     *(Replace `COM4` with your actual EL15 COM port.)*

   **What you should see:**
   - `*IDN?` → `ALIENTEK,EL15-OPEN,<factory_serial>,0.4.0-HW2.0`
   - `SYST:ERR?` → `0,"No error"`
   - `MEAS:VOLT?` → `0.00000` (with terminals open)
   - `MEAS:CURR?` → `0.00000`
   - `SYST:MEAS:TEMP?` → room/heatsink temperature in `°C` (for example `29.14`)
   - `DIAG:HW?` → live LCD ID (`0x985300` for JD9853 or `0x858552` for ST7789V), detected ADC type, and raw sensor readings
   - `SYST:HELP:TOP?` → `9,"ieee:IEEE / *","load:LOAD/MODE",...`

   You can also talk to the EL15 interactively with:
   - **macOS:** `screen /dev/cu.usbmodemEL1500011 115200` (exit: `Ctrl-A`, then `k`, then `y`)
   - **Linux:** `picocom -b 115200 /dev/ttyACM0`
   - **Windows:** **PuTTY** or **Tera Term** (Serial, `COMx`, `115200 8N1`, send LF/CRLF)

### Step 5.3 — Verify Bluetooth (Optional)

By default, Bluetooth is enabled at boot ([core/el15_ctrl.c](../core/el15_ctrl.c#L212)):
- **BLE device name:** `EL15_BLE` (GATT service `0xFFF0` advertised; `0xFFF1` notify + write-without-response, `0xFFF3` write-without-response; `0xFFF2` is read/notify only)
- **Classic BT SPP name:** `EL15_SPP`
- You can toggle Bluetooth ON/OFF on the device under **`MENU → COMM → Bluetooth`** or via SCPI (`SYST:COMM:BLE:ENAB 1|0`), and assign a custom `1..9`-char name (`SYST:COMM:BLE:NAME "EL15_1"`, applied immediately via `AT+RESET` and persisted in LittleFS).
- Sending plain ASCII SCPI lines (ending in `\n`) over BLE `FFF3` (or `FFF1`) or Classic SPP returns SCPI replies on `FFF1` notify; if compiled with `ATK_PROTO=1` (default), the stock `atk-xtool` app binary frames (`0xAF...`) are auto-detected on the same channel.

### Step 5.4 — Open the Zero-Install WebBLE / Web Serial Console (Optional)

1. Open https://ksstech.github.io/ate-alien-el15-open/ in **Chrome/Edge** (WebBLE + USB-C Web Serial) or **macOS/iOS Safari + `beacio`** (WebBLE).
2. *(Optional)* Upload the console bundle into your EL15's LittleFS (`/web/app.gz`) over USB-C so any offline browser can load the exact version stored inside the instrument:
   ```bash
   python3 tools/el15_web_upload.py web/console.html
   ```
3. For full per-OS browser setup, multi-unit naming, and troubleshooting, see [docs/WEB_AND_IOS.md](WEB_AND_IOS.md).

---

## Phase 6 — Future Updates (Hands-Free SCPI OTA)

Once open firmware is installed, **you no longer need to unplug USB-C or hold the `⚙` button** to install future updates.

1. Pull or edit code, run tests, and build the updated `.bin` image:
   ```bash
   make test
   make arm-fw
   ```
2. Flash directly over USB-C SCPI OTA (note: OTA takes the raw **`.bin`** file, not `.atk`). `tools/el15_ota.py` auto-detects the EL15 port on **macOS, Linux, AND Windows**:
   - **macOS / Linux:**
     ```bash
     python3 tools/el15_ota.py build/el15_open.bin
     # Optional explicit port: python3 tools/el15_ota.py -p /dev/ttyACM0 build/el15_open.bin
     ```
   - **Windows (PowerShell):**
     ```powershell
     py tools\el15_ota.py build\el15_open.bin
     # Optional explicit port: py tools\el15_ota.py -p COM4 build\el15_open.bin
     ```
3. **What happens automatically (~4–20 seconds depending on USB host)** ([tools/el15_ota.py](../tools/el15_ota.py#L182-L256)):
   1. Queries `*IDN?` and unlocks `SYST:DIAG ON`.
   2. Streams `build/el15_open.bin` into LittleFS (`/ota/stage.bin`) with position checks every 2 chunks.
   3. Verifies full-file CRC32 and Cortex-M4F vector table bounds on the EL15 (`SYST:OTA:VER? -> 1`) ([core/el15_ota.c](../core/el15_ota.c#L104-L179)).
   4. Copies the verified image into SRAM, programs `0x08001000..0x0801FFFF` from `.ramfunc`, and reboots automatically.
   5. Waits for USB-CDC to return and prints `After : ALIENTEK,EL15-OPEN,<factory_serial>,0.4.0-HW2.0` and `Err : 0,"No error"`.

> **Safety Guarantee:** If USB-C is disconnected during staging (before `Verified OK!`), the active firmware in `0x08001000` has not been touched at all — the EL15 keeps running normally. Even if power is lost during the brief SRAM commit, stock DFU (`Hold ⚙ + plug USB-C`) remains intact and recovers the unit immediately.

---

## Phase 7 — How to Revert to Stock Alientek Firmware (Anytime)

Because open firmware never overwrites the stock DFU bootloader (`0x080C8000..0x080D0FFF`), OEM NV (`0x080AF000`), or factory calibration (`0x080FA800`/`0x080FB000`/`0x080FF800`), returning to stock takes less than 30 seconds:

1. Obtain the official Alientek firmware file `atk_el15_v1.8.atk` from Alientek's official download archive (link documented in [docs/RESEARCH.md](RESEARCH.md#L50-L58)).
2. Put the EL15 into **Stock DFU Mode** (unplug USB-C → hold **`⚙`** → plug USB-C in → release after 2 seconds).
3. Check your hardware revision with `tools/el15_flash.py probe`:
   - If `Device ID` starts with **`07 03 14`** (**HW 2.x** — `LTD2220` ADC):
     ```bash
     python3 tools/el15_flash.py flash /path/to/atk_el15_v1.8.atk --pair second
     # Windows: py tools\el15_flash.py flash C:\path\to\atk_el15_v1.8.atk --pair second
     ```
   - If `Device ID` starts with **`07 03 0a`** (**HW 1.x** — `SC1641` ADC):
     ```bash
     python3 tools/el15_flash.py flash /path/to/atk_el15_v1.8.atk --pair first
     # Windows: py tools\el15_flash.py flash C:\path\to\atk_el15_v1.8.atk --pair first
     ```
   *(Alternatively, on Windows, run Alientek's official `ATK-EL15 UPGRADE.exe` while the EL15 is in DFU mode.)*
4. Wait for `Done.` — the EL15 reboots directly into stock Alientek firmware with all factory calibration intact.

---

## Phase 8 — Troubleshooting

| Symptom / Error | Cause | Exact Fix |
| --- | --- | --- |
| `EL15 DFU HID device 2E3C:5745 not found` | Unit not in DFU mode, or charge-only USB-C cable | Unplug USB-C, hold **`⚙`**, plug in a known **data** USB-C cable directly to the computer (avoid passive hubs), wait 2 s, release **`⚙`**, then re-run `tools/el15_flash.py probe`. |
| `Missing 'hidapi'` | `libhidapi` / Python `hidapi` not installed | **macOS:** `brew install hidapi`. **Linux:** `sudo apt install libhidapi-hidraw0`. **Windows:** `py -m pip install hidapi`. |
| `Windows serial support requires pyserial` | `pyserial` not installed on Windows | Run `py -m pip install pyserial`. |
| `Access is denied` on `COMx` (Windows) | Another terminal (`PuTTY`, `Tera Term`, Arduino Serial Monitor, IDE) holds the port open | Close all serial terminal apps using that `COM` port and retry. |
| `Failed to open EL15 DFU HID path` / `Permission denied` on `/dev/ttyACM0` (Linux) | Missing Linux `udev` rules or `dialout` group | Add `/etc/udev/rules.d/99-alientek-el15.rules` from [Phase 0](#ubuntu--debian-linux), reload `udev`, add user to `dialout`, and re-plug USB-C. |
| Screen stays completely black after flashing `el15_dumper.atk` | **Normal!** Stage 0 dumper has no LCD driver | Proceed to [Step 3.2](#step-32--find-the-el15-usb-cdc-serial-port) and look for `/dev/cu.usbmodem*`, `/dev/ttyACM*`, or `COMx`. |
| USB-CDC port does not appear within 2 s after first open-FW flash | First boot formats the `304 KiB` LittleFS partition (`~3–4 s`) | Wait 5 seconds and re-check the port list. |
| `Verify status: 0x00 (0x00/0x90 = OK)` | Normal success code returned by HW 2.0 DFU bootloader | No action needed — both `0x00` and `0x90` indicate success. |
| `Device ID mismatch` in `el15_flash.py` | Connected USB HID device does not have EL15 ID `07 03` | Confirm you are probing an Alientek EL15. Do **not** use `--force` on an unknown device. |
| Pressing `⏻` shows `Select MODE first` or `SET > OxP LIMIT!` | Active screen is `MAIN` (standby) or setpoint exceeds `OVP`/`OCP`/`OPP` | Select a mode (`MODE → CC/CV/CR/CP/BATT`) and ensure setpoint is within active protection limits. |
| `SYST:DFU` or `DIAG → ENTER DFU` reboots back into open firmware | Reset requires **`⚙`** held during startup so the Stage-1 boot stub jumps to `0x080C8000` ([app/el15_main.c](../app/el15_main.c#L2340-L2344)) | Hold **`⚙`** while triggering DFU, or unplug USB-C, hold **`⚙`**, and plug USB-C back in. |
| Unit seems frozen or OTA failed midway | Interrupted commit or stuck state | Unplug USB-C, hold **`⚙`**, plug USB-C back in → stock DFU (`2E3C:5745`) recovers the unit every time. Re-flash `build/el15_open.atk` via [Phase 4](#phase-4--flash-the-open-firmware-first-time-install). |

---

## Where to Go Next
- **Full SCPI Command List:** [docs/scpi/command-reference.md](scpi/command-reference.md)
- **Complete 18-Screen UI & Button Map:** [docs/GUI_MENU.md](GUI_MENU.md) and live hardware screenshots in [docs/screenshots/](screenshots/)
- **Calibration & Live Bench Verification:** [docs/CALIBRATION_AND_VERIFICATION.md](CALIBRATION_AND_VERIFICATION.md)
- **Hardware Pinout & Flash Memory Map:** [docs/HARDWARE_MAP.md](HARDWARE_MAP.md) and [docs/ARCHITECTURE.md](ARCHITECTURE.md)
- **Host Simulator (Test SCPI Without Hardware):** Run `make sim` to start a local SCPI-RAW TCP server on `127.0.0.1:5025` ([Makefile](../Makefile#L80-L81)).
