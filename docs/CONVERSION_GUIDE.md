# Alientek EL15 — Step-by-Step Conversion Guide (Beginner Friendly)

This guide walks a first-time user from an unmodified stock **Alientek EL15** DC electronic load to running **`ate-alien-el15-open` (`v0.1.10`)** with native **SCPI over USB-C** (single cable for power and control) and **SCPI over Bluetooth**.

Every command, address, and expected response in this document is verified against the source files in this repository. Follow the steps **in exact order**. Do not skip **Phase 3 (Mandatory Flash Backup)**.

---

## Read This First — Safety & Current Status (P1)

> [!CAUTION]
> **Electrical Safety Rules (Before You Touch Any Cable):**
> 1. **Disconnect all test leads, batteries, and power supplies** from the EL15 red/black banana terminals and the 4-wire XT30 remote-sense port before starting.
> 2. **Power the EL15 only from a standard 5 V USB-C port (`5 V ⎓ 2 A`, `4.75–5.25 V`).** The EL15 has no USB-PD negotiation ([docs/RESEARCH.md](RESEARCH.md#L10-L11)).
> 3. **Never unplug the USB-C cable while Flash erase or write is in progress.**

> [!IMPORTANT]
> **Current Firmware Scope (`v0.1.10`):**
> - **Working and live-verified on EL15 HW 2.0:** Stage 0 `1,024 KiB` Flash backup, OEM Sector `511` real hardware version (`HW 2.0`) and factory serial in `*IDN?` and `DIAG`, color LCD (`JD9853` / `ST7789V` auto-detect), 16-screen Focus-Ring UI, 9-button keypad, factory-calibrated voltmeter and dual-bank ammeter (OEM Sector `501`, adaptive `1200/2000 SPS` MUX-settle discard verified `0.016–0.041%` across `5–40 V` vs Keysight 34465A), active load regulation (`CC` single/dual-bank `1.20 A` handover, `CV`, `CR`, `CP`, `BATT`, 2-step `DCR` pulse, `93 W` sustained thermal soak with automatic fan ramp `0 → 3`) using composite `PA4/PA5` coarse + inverting fine vernier DAC (OEM Sector `502`), live `OVP`/`OCP`/`OPP`/`UVP`/`PB9` protection trips (`0x0FFF0000` hard-OFF), heatsink NTC temperature, `4 kHz` cooling fan PWM (`PA9`) and piezo buzzer (`PA10`), `304 KiB` LittleFS persistent settings and 8 profiles, USB-C CDC SCPI, Bluetooth (`BLE FFF0` + Classic `SPP`) SCPI + optional `atk-xtool` compatibility, on-device Context & SCPI Help, and hands-free SCPI OTA ([README.md](../README.md#L5-L7)).
> - **Pending:** Full `150 W` thermal soak test (verified up to `93 W` on `100 W` PSU channel).
> - **Hardware Revision Note:** `v0.1.10` is live-verified on **HW 2.0 (`LTD2220` ADC)**. **HW 1.x (`SC1641` ADC)** auto-detection is implemented from verified disassembly ([docs/DECOMPILED_FIRMWARE.md](DECOMPILED_FIRMWARE.md#L10-L15)) and host unit tests, but is **unverified on physical HW 1.x silicon**.

> [!TIP]
> **Can You Break (Brick) Your EL15 or Go Back to Stock?**
> The open firmware **never** erases the `4 KiB` Stage-1 boot stub (`0x08000000..0x08000FFF`), the real `36 KiB` stock USB-HID DFU bootloader (`0x080C8000..0x080D0FFF`), or your unit's factory calibration (`0x080FA800`, sector `501`) ([bsp/at32f403a/el15_flash_nzw.h](../bsp/at32f403a/el15_flash_nzw.h#L4-L10)). Holding the **`⚙` (Gear)** button while plugging in USB-C always returns the unit to stock DFU mode, where you can re-flash open firmware or restore official Alientek stock firmware at any time ([Phase 7](#phase-7--how-to-revert-to-stock-alientek-firmware-anytime)).

---

## Plain-English Glossary

| Term | Simple Meaning |
| --- | --- |
| **DFU** | *Device Firmware Upgrade* — the factory recovery mode built into the EL15 (`USB VID:PID 2E3C:5745`). Used for Stage 0 backup, first install, recovery, and returning to stock. |
| **`.bin` vs `.atk`** | `.bin` is the raw ARM firmware image (used for OTA updates). `.atk` is the same image wrapped in Alientek's 13-byte header + 4-byte XOR container (used for stock DFU flashing) ([tools/atk_tool.py](../tools/atk_tool.py#L1-L18)). |
| **USB-CDC** | A standard USB virtual serial port (`1209:E115`) that appears automatically on macOS and Linux with no special driver ([bsp/at32f403a/el15_usbd_cdc.c](../bsp/at32f403a/el15_usbd_cdc.c#L39-L47)). |
| **SCPI** | *Standard Commands for Programmable Instruments* — plain text commands such as `*IDN?` or `MEAS:VOLT?` sent over USB-CDC or Bluetooth ([docs/scpi/command-reference.md](scpi/command-reference.md)). |
| **OTA** | *Over-The-Air / Over-The-Wire Update* — updating open firmware over USB-CDC SCPI without unplugging cables or holding the DFU button ([tools/el15_ota.py](../tools/el15_ota.py)). |
| **SHA-256** | A unique digital fingerprint of a file. If two backups produce the exact same SHA-256 fingerprint, the reads are bit-for-bit identical. |
| **LittleFS** | A small power-loss-safe filesystem stored in a verified empty `304 KiB` Flash region (`0x08062000..0x080ADFFF`) for settings, 8 profiles, logs, and OTA staging ([bsp/at32f403a/el15_flash_nzw.h](../bsp/at32f403a/el15_flash_nzw.h#L19-L22)). |

---

## Phase 0 — What You Need

### Hardware
1. **Alientek EL15** DC Electronic Load (all load and sense leads disconnected).
2. **USB-C data cable** connected directly to a computer USB port.
   - **Important:** Do not use a charge-only USB-C cable. If the computer does not detect the EL15 in DFU mode, swap the cable first.
3. **Host computer running macOS or Linux.**
   - **OS Note:** `tools/el15_backup.py` and `tools/el15_ota.py` use Python's POSIX `termios` module with zero external `pip` packages ([tools/el15_backup.py](../tools/el15_backup.py#L25-L27), [tools/el15_ota.py](../tools/el15_ota.py#L5-L12)). They work natively on **macOS** and **Linux**. Native Windows execution is **unverified / not supported** because Windows Python lacks `termios`; Windows users should run these scripts inside Linux or WSL2 with USB passthrough (`usbipd-win`, **unverified**).

### Software Tools

Install the ARM cross-compiler, host C compiler, Python 3, and `hidapi`.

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

*(Optional — Linux USB permissions without `sudo`)*:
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

#### Verify Your Installed Tools
```bash
clang --version
arm-none-eabi-gcc --version
python3 --version
```
Every command above must print a version number without errors before you continue.

---

## Phase 1 — Build and Self-Test on Your Computer (No EL15 Connected Yet)

Do all compilation and automated self-tests **before** connecting the EL15.

1. Open a terminal and enter the repository directory:
   ```bash
   cd /path/to/ate-alien-el15-open
   ```
2. *(Optional)* If you want a custom owner label or Bluetooth advertising name, copy the example credentials file (this file is gitignored and stays private on your machine):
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
   - All `12` C test suites pass under AddressSanitizer and UndefinedBehaviorSanitizer (`ASan/UBSan`).
   - The mock backup prints: `Verified mock backup saved to build/mock_backup:` with `Flash: 1024 KB, SRAM: 224 KB` ([Makefile](../Makefile#L58-L60)).
4. Cross-compile both the **Stage 0 Flash Dumper** and the **Open Firmware**:
   ```bash
   make arm-all
   ```
   **What you should see:**
   - `build/el15_dumper.atk` — tiny read-only Stage 0 Flash dumper (about `3 KiB`).
   - `build/el15_open.bin` — raw open firmware binary (about `111.6 KiB`, fits inside the `124 KiB` Zero-Wait Flash slot) ([Makefile](../Makefile#L75-L91)).
   - `build/el15_open.atk` — `.atk`-wrapped open firmware for initial DFU install.
5. Verify that both `.atk` images build valid DFU frames (no hardware touched):
   ```bash
   python3 tools/el15_flash.py flash build/el15_dumper.atk --dry-run
   python3 tools/el15_flash.py flash build/el15_open.atk --dry-run
   ```
   **What you should see:** Both commands end with:
   ```text
   [dry-run] All DFU frames built and checksum-verified successfully.
   ```

> **Note on `atk-xtool` compatibility:** By default, `make arm-all` builds with `ATK_PROTO=1` so the stock Alientek Bluetooth mobile app (`atk-xtool`) still works alongside SCPI. To exclude it and save ~`1.8 KiB` of Flash, build with `make arm-fw ATK_PROTO=0` ([Makefile](../Makefile#L2-L3)).

---

## Phase 2 — Put the EL15 Into Stock DFU Mode and Probe It

1. Verify that **no wires or batteries** are connected to the EL15 front terminals or XT30 port.
2. Put the EL15 into **Stock DFU Mode** using either method:
   - **Method A (Hardware button — works in every state, even recovery):**
     1. Unplug the USB-C cable from the EL15.
     2. Press and **hold** the **`⚙` (Gear)** button on the front panel.
     3. While holding **`⚙`**, plug the USB-C cable from your computer into the EL15.
     4. Wait 2 seconds, then release **`⚙`**.
   - **Method B (From stock firmware menu):**
     1. Plug in USB-C normally.
     2. Open **`Settings → Others → DFU`** on the EL15 ([docs/RESEARCH.md](RESEARCH.md#L127-L129)).
3. Confirm that your computer sees the DFU USB-HID device (`VID=2E3C`, `PID=5745`):
   - **macOS:**
     ```bash
     ioreg -p IOUSB -w0 -l | grep -E "ATK-PTEL15|idVendor|idProduct" -B1 -A2
     ```
   - **Linux:**
     ```bash
     lsusb | grep -i 2e3c:5745
     ```
   If nothing appears, check your USB-C cable (must be a data cable) and retry **Method A**.
4. Probe the EL15 bootloader over USB-HID:
   ```bash
   python3 tools/el15_flash.py probe
   ```
   **What you should see** (example from an EL15 HW 2.0 unit):
   ```text
   DF 10 response (16 bytes payload): df 10 00 10 07 03 14 01 ...
   Device ID: 07 03 14 01
   ```
   - Write down your **4-byte `Device ID`**.
     - `07 03 14 01` → **HW 2.0** (`0x14 = 20 / 10 = 2.0`).
     - `07 03 0a 01` → **HW 1.0** (`0x0A = 10 / 10 = 1.0`).
   - You do **not** need to edit any files for your HW byte: `tools/el15_flash.py` reads your unit's `Device ID` from `DF 10` and automatically adapts the `.atk` segment header during flashing ([tools/el15_flash.py](../tools/el15_flash.py#L219-L234)).

---

## Phase 3 — MANDATORY Stage 0 Full Flash Backup

> [!WARNING]
> **Do not skip this phase.** Every EL15 has unique factory voltage and current calibration curves stored in Flash sector `501` (`0x080FA800`) and unit identity in sector `511` (`0x080FF800`) ([docs/HARDWARE_MAP.md](HARDWARE_MAP.md#L18)). Always archive a **double-read SHA-256 verified** backup before flashing any application firmware.

### Step 3.1 — Flash the Read-Only Stage 0 Dumper

The stock bootloader has no read command. `build/el15_dumper.atk` is a tiny (`~3 KiB`), strictly **read-only** image (it contains zero Flash erase/write code and keeps the load output OFF) that reads your chip's Flash over USB-CDC ([dumper/dumper_main.c](../dumper/dumper_main.c#L1-L10)).

1. With the EL15 still in DFU mode from Phase 2, run:
   ```bash
   python3 tools/el15_flash.py flash build/el15_dumper.atk
   ```
2. Wait until it prints `Verify status: 0x90 (0x90 = OK)` and `Done.` (takes about 2–3 seconds).
3. The EL15 reboots automatically into the dumper.
   - **Normal behavior:** The EL15 **screen stays dark/blank** while the Stage 0 dumper runs. The dumper intentionally omits the LCD driver so it stays tiny and read-only.

### Step 3.2 — Find the EL15 USB-CDC Serial Port

Wait 2 seconds after the reboot, then list the new USB serial port (`VID=1209`, `PID=E115`, serial `EL150001` — [bsp/at32f403a/el15_usbd_cdc.c](../bsp/at32f403a/el15_usbd_cdc.c#L70-L73)):

- **macOS:**
  ```bash
  ls /dev/cu.usbmodem*
  ```
  Example output: `/dev/cu.usbmodemEL1500011`
- **Linux:**
  ```bash
  ls /dev/ttyACM*
  ```
  Example output: `/dev/ttyACM0`

Save the port path in a shell variable for the next commands (replace with your exact path):
```bash
EL15_PORT=/dev/cu.usbmodemEL1500011   # macOS example
# EL15_PORT=/dev/ttyACM0              # Linux example
```

### Step 3.3 — Capture Pass 1 and Pass 2 Backups

Run the backup **twice** into two separate folders so you can prove both reads are 100% identical with zero USB bit errors:

```bash
python3 tools/el15_backup.py -p "$EL15_PORT" -o backup_el15/pass1
python3 tools/el15_backup.py -p "$EL15_PORT" -o backup_el15/pass2
```

**What you should see** for each run ([tools/el15_backup.py](../tools/el15_backup.py#L244-L248)):
```text
Verified LIVE backup saved to backup_el15/pass1:
  Flash: 1024 KB, SRAM: 224 KB, UID: <24 hex chars>
  bootloader_4k.bin  0x08000000 (  4,096 B) sha256=...
  option_bytes.bin   0x1FFFF800 (     64 B) sha256=...
  upper_flash.bin    0x08020000 (917,504 B) sha256=...
```

Check that `Flash:` reports `1024 KB` and `SRAM:` reports `224 KB`.

### Step 3.4 — Verify Bit-for-Bit Match and Archive Safely

1. Compare both manifests:
   ```bash
   diff -u backup_el15/pass1/manifest.json backup_el15/pass2/manifest.json
   ```
   **What you should see:** **Empty output** (exit code `0`) — every SHA-256 hash matches identically!
2. Double-check the binary files directly:
   - **macOS:**
     ```bash
     shasum -a 256 backup_el15/pass1/*.bin backup_el15/pass2/*.bin
     ```
   - **Linux:**
     ```bash
     sha256sum backup_el15/pass1/*.bin backup_el15/pass2/*.bin
     ```
   Confirm that `bootloader_4k.bin`, `option_bytes.bin`, and `upper_flash.bin` have identical hashes in `pass1` and `pass2`.
3. **Copy `backup_el15/` to safe off-machine storage** (cloud backup, NAS, or USB drive).
   - Never commit `backup_el15/` to git (it contains your unit's unique UID and calibration; `.gitignore` already ignores `backup_el15/`).

> **Honest Technical Note:** Flashing `el15_dumper.atk` over DFU replaces stock `seg1` (`0x08001000..`) with the dumper, while keeping `0x08000000..0x08000FFF` (`4 KiB` boot stub) and `0x08020000..0x080FFFFF` (stock `seg2`, `36 KiB` DFU bootloader, OEM NV, and factory calibration) completely untouched. Stock `seg1` is standard across units of the same hardware revision and is always available in Alientek's official `atk_el15_v1.8.atk` package ([docs/ARCHITECTURE.md](ARCHITECTURE.md#L181-L185)).

---

## Phase 4 — Flash the Open Firmware (First-Time Install)

1. Re-enter **Stock DFU Mode** using the hardware button:
   1. Unplug the USB-C cable from the EL15.
   2. Press and **hold** the **`⚙` (Gear)** button.
   3. While holding **`⚙`**, plug the USB-C cable back in.
   4. Wait 2 seconds, then release **`⚙`**.
2. Confirm the EL15 is in DFU mode:
   ```bash
   python3 tools/el15_flash.py probe
   ```
   You must see `DF 10 response` and your `Device ID` again.
3. Flash the full open firmware (`build/el15_open.atk`):
   ```bash
   python3 tools/el15_flash.py flash build/el15_open.atk
   ```
   **What you should see:**
   - Header accepted (`AF 11`), Flash erased (`AF 12`), progress counter climbing to `100.0%` (~`2,000` chunks, takes about 10–15 seconds), commit (`AF 14`), and `Verify status: 0x90 (0x90 = OK)` + `Done.`.
   - **Do not unplug USB-C until `Done.` appears.**
4. Wait 2 seconds as the EL15 reboots automatically.
   - **What you should see on the EL15 LCD:**
     - The color IPS screen lights up cleanly in landscape orientation on the **`MAIN / STANDBY`** screen (`LOAD:OFF`, live passive voltmeter `0.000 V`, heatsink temperature `~25–30 °C`, `PROF` selector, and bottom `OxP` protection summary).
     - The cooling fan stays **OFF** at idle.
     - On first boot, the firmware automatically formats the verified empty `304 KiB` LittleFS partition (`0x08062000..0x080ADFFF`) and loads your unit's factory calibration and identity read-only from sectors `501` (`0x080FA800`), `502` (`0x080FB000`), and `511` (`0x080FF800`) ([app/el15_main.c](../app/el15_main.c#L1256-L1284)).

---

## Phase 5 — Verify the Converted EL15

### Step 5.1 — Quick On-Device Button Check

The EL15 has **9 physical buttons** (non-touch screen) ([docs/GUI_MENU.md](GUI_MENU.md#L4-L11)):

| Button | Short Press | Long Press (`>= 1.0 s`) |
| --- | --- | --- |
| **`⚙` (Gear)** | Open / close `MENU` (`2 × 4` tile grid) | Open **2-page Context Help** for the highlighted item (on Page 2, press `OK` for the **9-category SCPI Help Matrix**) |
| **`⌂` (Home)** | Return to active operating screen (`MAIN`/`LOAD`/`BATT`/`DCR`) | Turn display backlight OFF immediately (any key wakes) |
| **`↩` (Back)** | Go 1 level up / cancel edit popover / exit `GRAPHS` pause | — |
| **`⏻` (Power)** | Emergency Load OFF (from any screen) / Load ON (`LOAD`/`BATT`) | Lock / unlock front-panel keypad (`LCK`) |
| **`▲ ▼ ◀ ▶`** | Move the **2 px cyan Focus Ring** / change digits or pan graphs (hold to auto-repeat) | — |
| **`OK`** | Open selected menu or Digit-Edit Popover / accept & save to Flash | — |

Try these two quick checks on the EL15:
1. Press **`⚙`** → confirm the 8-tile `MENU` grid opens (`MODE`, `PROTECT`, `GRAPHS`, `PROFILES`, `SENSE`, `COMM`, `SYSTEM`, `DIAG`).
2. Hold **`⚙`** for 1.5 seconds → confirm the **Context Help** overlay opens. Press **`▶`** for Page 2, then press **`OK`** to browse the `3 × 3` **SCPI Help Matrix**. Press **`⌂`** to return home.

### Step 5.2 — Verify Native SCPI Over USB-C (Single Cable!)

1. Find the EL15 USB-CDC port (it enumerates as `1209:E115` again):
   ```bash
   ls /dev/cu.usbmodem*    # macOS (e.g. /dev/cu.usbmodemEL1500011)
   # ls /dev/ttyACM*       # Linux (e.g. /dev/ttyACM0)
   ```
2. Run this zero-dependency Python smoke test (replace `/dev/cu.usbmodemEL1500011` with your exact port path):
   ```bash
   python3 - <<'EOF'
   import os, select, termios, time

   PORT = "/dev/cu.usbmodemEL1500011"  # Change to /dev/ttyACM0 on Linux
   fd = os.open(PORT, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
   a = termios.tcgetattr(fd)
   a[0] = a[1] = a[3] = 0
   a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
   a[4] = a[5] = termios.B115200
   termios.tcsetattr(fd, termios.TCSANOW, a)

   for cmd in ("*IDN?", "SYST:ERR?", "MEAS:VOLT?", "SYST:MEAS:TEMP?", "DIAG:HW?", "SYST:HELP:TOP?"):
       os.write(fd, (cmd + "\n").encode("ascii"))
       buf = b""
       t0 = time.time()
       while time.time() - t0 < 1.0:
           if select.select([fd], [], [], 0.05)[0]:
               buf += os.read(fd, 512)
               if b"\n" in buf:
                   break
       print(f"{cmd:<16} -> {buf.decode('ascii', 'replace').strip()}")
   os.close(fd)
   EOF
   ```
   **What you should see:**
   - `*IDN?` → `ALIENTEK,EL15-OPEN,<factory_serial>,0.1.10-HW2.0`
   - `SYST:ERR?` → `0,"No error"`
   - `MEAS:VOLT?` → `0.0000` (with terminals open)
   - `SYST:MEAS:TEMP?` → room/heatsink temperature in `°C` (for example `27.4`)
   - `DIAG:HW?` → live LCD ID (`0x985300` for JD9853), detected ADC type, and raw sensor readings
   - `SYST:HELP:TOP?` → `9,"ieee:IEEE / *","load:LOAD/MODE",...`

   You can also talk to the EL15 interactively with `screen /dev/cu.usbmodemEL1500011 115200` (exit `screen` with `Ctrl-A` then `k` then `y`) or `picocom -b 115200 /dev/ttyACM0`.

### Step 5.3 — Verify Bluetooth (Optional)

By default, Bluetooth is enabled at boot ([app/el15_main.c](../app/el15_main.c#L1247)):
- **BLE device name:** `EL15_BLE` (GATT service `0xFFF0`, notify `0xFFF1`, write `0xFFF2`)
- **Classic BT SPP name:** `EL15_SPP`
- You can toggle Bluetooth ON/OFF on the device under **`MENU → COMM → Bluetooth`** or via SCPI (`SYST:COMM:BLE:ENAB 1|0`).
- Sending plain ASCII SCPI lines (ending in `\n`) over BLE `FFF2` or Classic SPP returns SCPI replies; if compiled with `ATK_PROTO=1` (default), the stock `atk-xtool` app binary frames (`0xAF...`) are auto-detected on the same channel.

---

## Phase 6 — Future Updates (Hands-Free SCPI OTA)

Once open firmware is installed, **you no longer need to unplug USB-C or hold the `⚙` button** to install future updates.

1. Pull or edit code, run tests, and build the updated `.bin` image:
   ```bash
   make test
   make arm-fw
   ```
2. Flash directly over USB-C SCPI OTA (note: OTA takes the raw **`.bin`** file, not `.atk`):
   - **macOS (auto-detects `/dev/cu.usbmodemEL15*`):**
     ```bash
     python3 tools/el15_ota.py build/el15_open.bin
     ```
   - **Linux (specify your serial port with `-p`):**
     ```bash
     python3 tools/el15_ota.py -p /dev/ttyACM0 build/el15_open.bin
     ```
3. **What happens automatically (~30–35 seconds total)** ([tools/el15_ota.py](../tools/el15_ota.py#L75-L127)):
   1. Queries `*IDN?` and unlocks `SYST:DIAG ON`.
   2. Streams `build/el15_open.bin` into LittleFS (`/ota/stage.bin`) with position checks every 2 chunks.
   3. Verifies full-file CRC32 and Cortex-M4F vector table bounds on the EL15 (`SYST:OTA:VER? -> 1`) ([core/el15_ota.c](../core/el15_ota.c#L106-L154)).
   4. Copies the verified image into SRAM, programs `0x08001000..0x0801FFFF` from `.ramfunc`, and reboots automatically.
   5. Waits for USB-CDC to return and prints `After : ALIENTEK,EL15-OPEN,HW0001,...` and `Err : 0,"No error"`.

> **Safety Guarantee:** If USB-C is disconnected during staging (before `Verified OK!`), the active firmware in `0x08001000` has not been touched at all — the EL15 keeps running normally. Even if power is lost during the brief SRAM commit, stock DFU (`Hold ⚙ + plug USB-C`) remains intact and recovers the unit immediately.

---

## Phase 7 — How to Revert to Stock Alientek Firmware (Anytime)

Because open firmware never overwrites the stock DFU bootloader (`0x080C8000..0x080D0FFF`), OEM NV (`0x080AF000`), or factory calibration (`0x080FA800`), returning to stock takes less than 30 seconds:

1. Obtain the official Alientek firmware file `atk_el15_v1.8.atk` from Alientek's official download archive (link documented in [docs/RESEARCH.md](RESEARCH.md#L48-L55)).
2. Put the EL15 into **Stock DFU Mode** (unplug USB-C → hold **`⚙`** → plug USB-C in → release after 2 seconds).
3. Check your hardware revision with `python3 tools/el15_flash.py probe`:
   - If `Device ID` is **`07 03 14 01`** (**HW 2.x** — `LTD2220` ADC):
     ```bash
     python3 tools/el15_flash.py flash /path/to/atk_el15_v1.8.atk --pair second
     ```
   - If `Device ID` is **`07 03 0a 01`** (**HW 1.x** — `SC1641` ADC):
     ```bash
     python3 tools/el15_flash.py flash /path/to/atk_el15_v1.8.atk --pair first
     ```
   *(Alternatively, on Windows, run Alientek's official `ATK-EL15 UPGRADE.exe` while the EL15 is in DFU mode.)*
4. Wait for `Done.` — the EL15 reboots directly into stock Alientek firmware with all factory calibration intact.

---

## Phase 8 — Troubleshooting

| Symptom / Error | Cause | Exact Fix |
| --- | --- | --- |
| `EL15 DFU HID device 2E3C:5745 not found` | Unit not in DFU mode, or charge-only USB-C cable | Unplug USB-C, hold **`⚙`**, plug in a known **data** USB-C cable directly to the computer (avoid passive hubs), wait 2 s, release **`⚙`**, then re-run `python3 tools/el15_flash.py probe`. |
| `Missing 'hidapi'` | `libhidapi` / Python `hidapi` not installed | macOS: `brew install hidapi`. Linux: `sudo apt install libhidapi-hidraw0` or `pip install hidapi`. |
| `Failed to open EL15 DFU HID path` / `Permission denied` on `/dev/ttyACM0` (Linux) | Missing Linux `udev` rules or `dialout` group | Add `/etc/udev/rules.d/99-alientek-el15.rules` from [Phase 0](#ubuntu--debian-linux), reload `udev`, add user to `dialout`, and re-plug USB-C. |
| Screen stays completely black after flashing `el15_dumper.atk` | **Normal!** Stage 0 dumper has no LCD driver | Proceed to [Step 3.2](#step-32--find-the-el15-usb-cdc-serial-port) and look for `/dev/cu.usbmodem*` or `/dev/ttyACM*`. |
| `No /dev/cu.usbmodem* port found` when running `el15_ota.py` on Linux | Default auto-detect checks macOS `/dev/cu.usbmodem*` paths | Pass your Linux port explicitly: `python3 tools/el15_ota.py -p /dev/ttyACM0 build/el15_open.bin` ([tools/el15_ota.py](../tools/el15_ota.py#L55-L61)). |
| `Device ID mismatch` in `el15_flash.py` | Connected USB HID device does not have EL15 ID `07 03` | Confirm you are probing an Alientek EL15. Do **not** use `--force` on an unknown device. |
| Pressing `⏻` shows `Select MODE first` or `SET > OxP LIMIT!` | Active screen is `MAIN` (standby) or setpoint exceeds `OVP`/`OCP`/`OPP` | Select a mode (`MODE → CC/CV/CR/CP/BATT`) and ensure setpoint is within active protection limits. |
| `SYST:DFU` or `DIAG → ENTER DFU` reboots back into open firmware | Reset requires **`⚙`** held during startup so the Stage-1 boot stub jumps to `0x080C8000` ([app/el15_main.c](../app/el15_main.c#L1541-L1545)) | Hold **`⚙`** while triggering DFU, or simply unplug USB-C, hold **`⚙`**, and plug USB-C back in. |
| Unit seems frozen or OTA failed midway | Interrupted commit or stuck state | Unplug USB-C, hold **`⚙`**, plug USB-C back in → stock DFU (`2E3C:5745`) recovers the unit every time. Re-flash `build/el15_open.atk` via [Phase 4](#phase-4--flash-the-open-firmware-first-time-install). |

---

## Where to Go Next
- **Full SCPI Command List:** [docs/scpi/command-reference.md](scpi/command-reference.md)
- **Complete 16-Screen UI & Button Map:** [docs/GUI_MENU.md](GUI_MENU.md) and interactive mockups in [docs/ui/index.html](ui/index.html)
- **Hardware Pinout & Flash Memory Map:** [docs/HARDWARE_MAP.md](HARDWARE_MAP.md) and [docs/ARCHITECTURE.md](ARCHITECTURE.md)
- **Host Simulator (Test SCPI Without Hardware):** Run `make sim` to start a local SCPI-RAW TCP server on `127.0.0.1:5025` ([Makefile](../Makefile#L62-L63)).
