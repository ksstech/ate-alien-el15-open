# WebBLE SCPI Console, LittleFS Hosting & Multi-Platform Browser Guide

The `web/` directory provides a **zero-build, zero-CDN** SCPI-99 control panel designed for **high legibility and effortless touch/mouse control** (large tabular numerals, `>= 44 px` targets, high-contrast dark theme) with built-in hardware safety guards.

- **Live GitHub Pages URL (HTTPS, auto-deployed by [.github/workflows/pages.yml](../.github/workflows/pages.yml)):** https://ksstech.github.io/ate-alien-el15-open/
- **Direct Standalone Console URL:** https://ksstech.github.io/ate-alien-el15-open/console.html

---

## 1. Communications Flow & Privacy Model

The console separates static asset delivery from instrument communication into two independent phases:

1. **Phase 1 — One-Time Static Page Download (HTTPS):**
   - Your browser downloads `index.html`, `console.html`, `manifest.json`, and `sw.js` from GitHub Pages (or a self-hosted server).
   - The **network-first Service Worker** (`web/sw.js`, cache `el15-pwa-v2`) fetches fresh copies when online and falls back to the local browser cache when offline, so the PWA loader works with zero internet access once opened.
   - On first connection to an EL15 that hosts `/web/app.gz` in LittleFS, `index.html` queries `SYST:WEB:INFO?`, checks `localStorage` for a `(size, crc32)` hit (`0 ms` instant launch on every repeat connect), or downloads `/web/app.gz` in `256 B` pages via `SYST:WEB:READ?` (`~6.5 s` over BLE), verifies IEEE CRC32, decompresses with `DecompressionStream('gzip')`, and mounts the verified console inside `<iframe sandbox="allow-scripts allow-downloads">`.
2. **Phase 2 — 100% Local Instrument Control (Zero Cloud Traffic):**
   - Every SCPI command, voltage/current reading, trace sample, and unit serial number travels **directly point-to-point** between your browser and the EL15 over local **Bluetooth LE radio** (`0xFFF0`) or **USB-C Web Serial** (`115200` 8N1) (or loopback `127.0.0.1` WebSocket for the host simulator).
   - **Zero** measurements, commands, or device identifiers ever leave your bench or contact GitHub.

---

## 2. Live-Verified HW 2.0 BLE GATT Profile

Verified live on physical EL15 HW 2.0 (`0xFFF0` present in BLE advertising packets; canonical 128-bit UUID `0000fff0-0000-1000-8000-00805f9b34fb`):

| Characteristic UUID | Handle | Live Properties | Role |
| --- | --- | --- | --- |
| `0000fff1-0000-1000-8000-00805f9b34fb` | `0x0002` (CCCD `0x0004`) | `write-without-response`, `notify` | **SCPI RX notify** (and writable TX fallback) |
| `0000fff2-0000-1000-8000-00805f9b34fb` | `0x0005` (CCCD `0x0007`) | `read`, `notify` | **Read-only** — do **not** write TX here |
| `0000fff3-0000-1000-8000-00805f9b34fb` | `0x0008` | `write-without-response` | **Preferred SCPI TX write** (`<= 20 B` chunks) |

- **Sustained SCPI-over-BLE Throughput:** `3,833 B/s` (`10/10` `TRAC:DATA? 1,0,32` = `4,600 B` in `1.200 s`, `0,"No error"`).
- **Full LittleFS Bundle Download over BLE:** `12,659 B` (`50` chunks) verified in `6.501 s` (`1,947 B/s` raw / `3,895 B/s` hex, bit-exact CRC32 and SHA-256).

---

## 3. Architecture: Standalone Console + Offline LittleFS PWA Loader

| File | Purpose |
| --- | --- |
| [web/console.html](../web/console.html) | Full standalone SCPI console (**`12.56 KiB`** gzipped, `12,858 B`, `CRC32 = B68154AF`): `WebBLE (Bluetooth LE)` (`0000fff0-...` / `EL15` filter) + `WebBLE (All BLE devices)` (`acceptAllDevices: true`), Web Serial (`115200` 8N1 TX+RX), WebSocket (`ws_bridge.py`), and `postMessage` iframe bridge mode; CC/CV/CR/CP/BATT/DCR/TRAN/LIST/Timer controls, Protections, Profiles, rolling `V/I/P` canvas plot, `TRAC:DATA?` waveform fetch + CSV export, and raw SCPI terminal. |
| [web/index.html](../web/index.html) | Compact offline-cached PWA loader shell owning the top-level transport (`WebBLE (Bluetooth LE)`, `WebBLE (All BLE devices)`, `Web Serial`, `WebSocket`), permanent crimson **`⏻ EMERGENCY LOAD OFF`** button, and top-level BLE command blocklist. Queries `SYST:WEB:INFO?`, mounts cached or LittleFS-downloaded `/web/app.gz` inside `<iframe sandbox="allow-scripts allow-downloads">`, and falls back seamlessly to `./console.html` when empty or on older firmware. |
| [web/manifest.json](../web/manifest.json) & [web/sw.js](../web/sw.js) | Standard PWA manifest and **network-first Service Worker with offline cache fallback (`el15-pwa-v2`)**. |
| [web/ws_bridge.py](../web/ws_bridge.py) | Loopback RFC 6455 WebSocket ↔ SCPI-RAW TCP bridge (`127.0.0.1:8080 <-> 127.0.0.1:5025`, CSWSH `Origin` allowlist enforced). |
| [tools/el15_web_upload.py](../tools/el15_web_upload.py) | Cross-platform USB-CDC / TCP uploader that packs (`gzip -9`, `<= 64 KiB`), uploads `/web/app.gz` atomically via `SYST:WEB:BEG/DATA/FIN`, and verifies `SYST:WEB:INFO?` + head/tail `SYST:WEB:READ?`. |

---

## 4. Platform × Browser Support Matrix

| Platform | Browser | Supported Transports | Required URL | Setup / Permissions |
| --- | --- | --- | --- | --- |
| **macOS (`26.0+`, Apple silicon)** | **Safari + `beacio`** (`$0/yr`) | **WebBLE** (`WebSocket` via bridge) | **Strictly `https://`** (e.g. GitHub Pages — `http://127.0.0.1` is **not** supported by `beacio`) | Install free `beacio` (`https://beacio.com/setup`), enable extension for site, allow Bluetooth in macOS Privacy & Security, reload page, click **`Connect`**. |
| **iOS / iPadOS (`18+`)** | **Safari + `beacio`** (`$0/yr`) | **WebBLE** | **Strictly `https://`** in a regular Safari tab (not an in-app preview frame) | Install `beacio` (`https://beacio.com/setup`), enable under Settings → Apps → Safari → Extensions → `beacio`, allow Websites, reload page, tap **`Connect`**. |
| **iOS / iPadOS** | **Bluefy** (`$0/yr`) | **WebBLE** | **`https://`** (GitHub Pages) | Free alternative iOS WebBLE browser (no Apple Developer fee); open URL and tap **`Connect`**. |
| **macOS** | **Chrome / Edge / Opera** | **WebBLE** + **USB-C Web Serial** (`115200` 8N1) + **WebSocket** | **`https://`** or **`http://127.0.0.1:8000/`** | Zero extensions; grant Bluetooth under System Settings → Privacy & Security → Bluetooth. |
| **Windows 10 / 11** | **Chrome / Edge** | **WebBLE** + **USB-C Web Serial** + **WebSocket** | **`https://`** or **`http://127.0.0.1:8000/`** | Turn Bluetooth radio ON; USB-C uses inbox `usbser.sys` CDC-ACM driver (no custom driver). |
| **Linux** | **Chrome / Chromium / Edge** | **WebBLE** + **USB-C Web Serial** + **WebSocket** | **`https://`** or **`http://127.0.0.1:8000/`** | Active `bluez`/`bluetoothd` for WebBLE (older Chromium builds may require `chrome://flags/#enable-experimental-web-platform-features` or `#enable-web-bluetooth-new-permissions-backend`, distro-dependent); add user to `dialout`/`uucp` group for `/dev/ttyACM*`. |
| **Android** | **Chrome / Edge** | **WebBLE** | **`https://`** (GitHub Pages) | Grant Nearby Devices / Bluetooth permission (Web Serial is not supported on Android). |
| **All OS** | **Firefox** / Safari without `beacio` (or macOS `< 26` / Intel Mac) | **WebSocket** only (`web/ws_bridge.py`) | **`http://127.0.0.1:8000/`** | No native Web Bluetooth or Web Serial; use `ws_bridge.py` with local TCP SCPI host/simulator, or use Chrome/Edge. |

---

## 5. Step-by-Step Setup Guides

### A. macOS (`26.0+` Apple silicon) — Safari + `beacio` (`$0/yr`)
1. Install the free `beacio` Safari Web Bluetooth extension from `https://beacio.com/setup`.
2. Open **Safari → Settings → Extensions** and enable **`beacio`**.
3. Open **System Settings → Privacy & Security → Bluetooth** and allow Safari / `beacio`.
4. Open https://ksstech.github.io/ate-alien-el15-open/ in Safari (must be **`https://`**; plain `http://127.0.0.1` will **not** inject `navigator.bluetooth` under `beacio`).
5. Click the **`beacio`** icon in Safari's toolbar and click **Enable Web Bluetooth** for `ksstech.github.io`, then **reload** the page.
6. Click the page's blue **`Connect`** button and select your EL15 in the Bluetooth picker.
   - **Important:** The `beacio` toolbar icon only grants per-site permission; the page's **`Connect`** button opens the BLE device picker.
   - Both `web/index.html` and `web/console.html` call `navigator.bluetooth.requestDevice()` synchronously inside the click handler (zero prior `await`), attach `characteristicvaluechanged` before `startNotifications()`, and display an amber enable hint if `beacio` reports that Web Bluetooth is not yet enabled for the site.

### B. iPhone / iPad (`iOS / iPadOS 18+`) — Safari + `beacio` (or `Bluefy`)
1. Install **`beacio`** from `https://beacio.com/setup` (or install **Bluefy** from the App Store).
2. Open **Settings → Apps → Safari → Extensions → `beacio`**: enable **Allow Extension** and set **Websites → Allow** (or tap the Safari Page Menu → **Manage Extensions** → enable `beacio` on the site).
3. Open https://ksstech.github.io/ate-alien-el15-open/ in a regular Safari tab (not an in-app preview frame).
4. Reload if prompted, then tap **`Connect`** and select your EL15.

### C. Desktop Localhost (Chrome / Edge — Zero Internet Needed)
```bash
python3 -m http.server 8000 --directory web --bind 127.0.0.1
```
Open `http://127.0.0.1:8000/` in **Chrome** or **Edge** for native **WebBLE** and **USB-C Web Serial (`115200` 8N1)**. (Do **not** use `http://127.0.0.1` with Safari + `beacio`; `beacio` requires `https://`.)

For the host simulator without physical hardware:
```bash
make sim                           # Terminal 1: TCP 127.0.0.1:5025
python3 web/ws_bridge.py 8080 5025 # Terminal 2: WS ws://127.0.0.1:8080
```
Select **WebSocket** (`ws://127.0.0.1:8080`) and click **`Connect`**.

### D. Upload the Console Bundle Into EL15 LittleFS (One-Time per Update, USB-C)
```bash
make web-pack                                     # Creates build/el15_console.html.gz + prints CRC32
python3 tools/el15_web_upload.py web/console.html # Auto-detects USB-CDC port (macOS/Linux/Windows)
```
The uploader unlocks `SYST:DIAG ON`, stages `/web/app.tmp`, verifies IEEE CRC32 + atomic rename to `/web/app.gz`, checks `SYST:WEB:INFO?` + head/tail `SYST:WEB:READ?`, and re-locks `SYST:DIAG OFF` automatically.

---

## 6. Multi-Unit Bench Naming & Device Selection

1. **Assign Unique Names (USB-C SCPI, Load OFF):**
   Give each EL15 on your bench a unique `1..9`-character name (`[A-Za-z0-9_-]`):
   ```text
   SYST:COMM:BLE:NAME "EL15_1"
   SYST:COMM:BLE:NAME "EL15_2"
   ```
   The firmware programs `AT+SBN<name>_BLE` + `AT+SSN<name>_SPP`, executes `AT+RESET` so the new broadcast name (`EL15_1_BLE`, `EL15_2_BLE`) applies immediately, and persists it in LittleFS `/cfg/settings.bin` across reboots ([bsp/at32f403a/el15_bsp_io.c](../bsp/at32f403a/el15_bsp_io.c#L452-L475)).
2. **Keep the `EL15` Prefix:**
   Keeping `EL15` at the start of the name ensures the unit stays visible in the filtered **`WebBLE (Bluetooth LE)`** picker and stands out from other `0xFFF0` bench instruments. If you rename a unit without the `EL15` prefix, choose **`WebBLE (All BLE devices)`** (`acceptAllDevices: true`) in the transport dropdown.
3. **Verify Identity & Control Multiple Units:**
   After connecting, check the factory serial number in the `*IDN?` header line at the top of the console. Open separate browser tabs to monitor or control multiple EL15 units simultaneously.

---

## 7. Built-In Safety Controls in the Web Console

1. **Immediate Preemptive Emergency Stop (`⏻ EMERGENCY LOAD OFF` / `⏻ LOAD OFF`):**
   Permanently visible in both the top-level loader bar (`web/index.html`) and standalone `web/console.html`. Clicking it immediately aborts/preempts any in-flight query (`abortQ` / `abortQueue`, zero wait behind stalled `TRAC:DATA?` transfers), writes `INP OFF` directly to the wire (with a single `30 ms` retry on transient BLE GATT-busy error), notifies the child iframe (`{ type: 'estopped' }`), and cancels any open `LOAD ON` confirmation modal.
2. **Live-Hardware Two-Step `Confirm LOAD ON` Guard:**
   Clicking `LOAD ON` opens the modal with `Confirm LOAD ON` disabled (`"Reading live settings from EL15..."`) and queries live `FUNC:MODE?`, `FUNC?`, active mode setpoint(s), and `OVP / OCP / OPP` directly from the EL15 before enabling confirmation (protected by a monotonic `onModalSeq` race guard so canceling or hitting Emergency OFF never re-enables Confirm, and front-panel edits are always reflected accurately).
3. **Full 10-Bit Fault Banner & BT Failsafe Warning:**
   Decodes all **10** exact `STAT:QUES:COND?` bits from [core/el15_safety.h](../core/el15_safety.h#L15-L26) (`OVP`, `OCP`, `OPP`, `OTP`, `UVP`, `REV`, `LEAK`, `SUP_UV`, `NTC`, `EXT_IC`) with one-tap `INP:PROT:CLE`, and displays an amber warning banner whenever `SYST:COMM:BT:FAIL?` is `0` over BLE.
4. **Defense-in-Depth BLE Privilege Isolation:**
   - `web/console.html` contains zero OTA/DFU/Web-write controls and sanitizes profile names (`.replace(/["\r\n;]/g, '')`).
   - `web/index.html` enforces a top-level per-`;`-segment `BLE_BLOCK` regex blocking direct, semicolon-smuggled, and SCPI-99 relative-chain privileged commands (`SYST:OTA:*`, `SYST:DFU`, `SYST:DIAG`, `SYST:WEB:BEG/DATA/FIN/CLE`, `DIAG:*`, and relative `;WEB:BEG` / `;OTA:*` / `;DFU` / `;DIAG`).
   - EL15 firmware independently enforces USB-CDC (`chan == 0`) + `SYST:DIAG ON` + Load OFF in hardware (`-200` / `-221`), and aborts any incomplete `/web/app.tmp` on `SYST:DIAG OFF`, 5-minute `DIAG` timeout, or `*RST`.

---

## 8. Bench Troubleshooting Checklist

- **No PIN — Do NOT Pair in OS Bluetooth Settings:** Firmware sends `AT+SPR0` (no pairing prompt). If the EL15 was paired in macOS/Windows/iOS Bluetooth settings, **Forget / Remove** it from OS Bluetooth settings and connect strictly through the browser's **`Connect`** button.
- **Empty Picker / Single-Client BLE Exclusivity (`bt_pb8`):** The EL15 Bluetooth module accepts **only one** BLE central connection at a time. If another client (such as a phone app or a Raspberry Pi BLE bridge service like `ate-load-el15-bridge.service`) is connected, `DIAG:HW?` reports `bt_pb8 = 1` and the EL15 stops advertising. Disconnect or stop the other BLE central so `bt_pb8 = 0` and advertising resumes.
- **macOS CoreBluetooth Cached Name:** After renaming an EL15 with `SYST:COMM:BLE:NAME`, macOS may briefly display the old cached BLE name in the picker. Toggle macOS Bluetooth **OFF → ON** (or connect once) to refresh CoreBluetooth's name cache.
- **`beacio` Says "not enabled Web Bluetooth" / "Reload this page":** Enable the `beacio` extension for the current `https://` origin in Safari's toolbar or **Settings → Extensions**, reload the page, then click **`Connect`**.
- **Self-Hosting Alternatives (Offline / LAN HTTPS):**
  - **GitHub Pages (Default):** Zero setup, automatic HTTPS, cached offline by `sw.js` (`el15-pwa-v2`).
  - **Desktop Localhost (Chrome/Edge only):** `python3 -m http.server 8000 --directory web --bind 127.0.0.1` (`http://127.0.0.1:8000/`).
  - **LAN HTTPS (Safari + `beacio` without GitHub):** Serve `web/` behind a local HTTPS reverse proxy using **Tailscale `*.ts.net`**, **Caddy** with DNS-01 TLS, or **`mkcert`** with a trusted local CA certificate.
