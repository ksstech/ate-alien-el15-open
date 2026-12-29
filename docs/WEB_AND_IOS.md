# WebBLE SCPI Console, LittleFS Hosting & `$0/yr` iOS / Safari (`beacio`) Strategy

The `web/` directory provides a **zero-build, zero-CDN** SCPI-99 control panel designed around the **70+ user ergonomics baseline** (large tabular numerals, `>= 44 px` touch targets, high-contrast dark theme) and **P1 safety invariants**.

---

## 1. Live-Verified HW 2.0 BLE GATT Profile (Stage W1.1)

Verified live on physical EL15 HW 2.0 (`EL15_BLE`, `0xFFF0` present in BLE advertisement packet):

| Characteristic UUID | Handle | Live Properties | Role |
| --- | --- | --- | --- |
| `0000fff1-0000-1000-8000-00805f9b34fb` | `0x0002` (CCCD `0x0004`) | `write-without-response`, `notify` | **SCPI RX notify** (and writable TX fallback) |
| `0000fff2-0000-1000-8000-00805f9b34fb` | `0x0005` (CCCD `0x0007`) | `read`, `notify` | **Read-only** — do **not** write TX here |
| `0000fff3-0000-1000-8000-00805f9b34fb` | `0x0008` | `write-without-response` | **Preferred SCPI TX write** (`<= 20 B` chunks) |

- **Sustained Live SCPI-over-BLE Throughput:** `3,833 B/s` (`10/10` `TRAC:DATA? 1,0,32` = `4,600 B` in `1.200 s`, `0,"No error"`), supporting `<= 20 B` TX chunking with zero dropped bytes and extended ATT notifications (`<= 256 B` chunks on BlueZ).

---

## 2. Architecture: Standalone Console + Offline LittleFS PWA Loader

| File | Purpose |
| --- | --- |
| [web/console.html](../web/console.html) | Full standalone SCPI console (`11.47 KiB` gzipped): Web Bluetooth (`navigator.bluetooth`), Web Serial (`115200` 8N1 TX+RX), WebSocket (`ws_bridge.py`), and `postMessage` iframe bridge mode; CC/CV/CR/CP/BATT/DCR/TRAN/LIST/Timer controls, Protections, Profiles, rolling `V/I/P` canvas plot, `TRAC:DATA?` waveform fetch + CSV export, and raw SCPI terminal. |
| [web/index.html](../web/index.html) | Ultra-compact offline-cached PWA loader shell owning the top-level transport + permanent crimson **`⏻ EMERGENCY LOAD OFF`** button (`INP OFF`) + top-level P1 BLE command blocklist (blocks `SYST:OTA:*`, `SYST:DFU`, `SYST:DIAG`, `SYST:WEB:BEG/DATA/FIN`, `DIAG:*` per `;`-separated segment). Queries `SYST:WEB:INFO?`, launches cached console in `0 ms` on `(size, crc32)` hit or fetches `/web/app.gz` via `SYST:WEB:READ?`, verifies IEEE CRC32, decompresses via `DecompressionStream('gzip')`, and mounts inside `<iframe sandbox="allow-scripts allow-downloads">`. Falls back seamlessly to `./console.html` when empty or on older firmware. |
| [web/manifest.json](../web/manifest.json) & [web/sw.js](../web/sw.js) | Standard PWA manifest and offline cache-first Service Worker. |
| [web/ws_bridge.py](../web/ws_bridge.py) | Loopback RFC 6455 WebSocket ↔ SCPI-RAW TCP bridge (`127.0.0.1:8080 <-> 127.0.0.1:5025`, CSWSH `Origin` allowlist enforced). |
| [tools/el15_web_upload.py](../tools/el15_web_upload.py) | Cross-platform USB-CDC / TCP uploader that packs (`gzip -9`, `<= 64 KiB`), uploads `/web/app.gz` atomically via `SYST:WEB:BEG/DATA/FIN`, and verifies `SYST:WEB:INFO?` + head/tail `SYST:WEB:READ?`. |

---

## 3. Usage (Desktop, GitHub Pages & `$0/yr` iOS / Safari via `beacio`)

### A. Upload the Console Bundle Into EL15 LittleFS (One-Time per Update, USB-C)
```bash
make web-pack                                    # Creates build/el15_console.html.gz + prints CRC32
python3 tools/el15_web_upload.py web/console.html # Auto-detects USB-CDC port (macOS/Linux/Windows)
```

### B. Localhost (HTTPS Not Required on `127.0.0.1`)
```bash
python3 -m http.server 8000 --directory web --bind 127.0.0.1
```
Open `http://127.0.0.1:8000/` in Chrome/Edge (WebBLE + Web Serial) or Safari with `beacio` (WebBLE). For the host simulator without hardware:
```bash
make sim                           # Terminal 1: TCP 127.0.0.1:5025
python3 web/ws_bridge.py 8080 5025 # Terminal 2: WS ws://127.0.0.1:8080
```

### C. GitHub Pages & `$0/yr` iOS / iPadOS / macOS Safari (`beacio`)
- **Why `$0/yr`:** Serving `web/` over HTTPS (e.g., GitHub Pages) caches `index.html` + `sw.js` offline in Safari; no Apple Developer fee or 7-day Xcode re-signing is needed.
- **Safari 26+ / iOS / iPadOS / macOS (`beacio`):** Install the Web Bluetooth extension from `https://beacio.com/setup`. Both `web/index.html` and `web/console.html` call `navigator.bluetooth.requestDevice()` synchronously inside the user tap/click handler (zero prior `await`), attach `characteristicvaluechanged` before `startNotifications()`, and display a direct link to `https://beacio.com/setup` whenever `navigator.bluetooth` is absent.
- **Alternative iOS browser:** Bluefy also exposes `navigator.bluetooth` for `0xFFF0` / `EL15_BLE`.

---

## 4. P1 Safety Controls in the Web Console
1. **Priority Emergency Stop (`⏻ LOAD OFF`):** Permanently visible in both the top-level loader bar and `console.html`; jumps ahead of queued polling commands and sends `INP OFF` with zero confirmation delay.
2. **Two-Step `LOAD ON` Guard:** Clicking `LOAD ON` opens a confirmation modal displaying active Mode, Setpoint, and active `OVP / OCP / OPP` limits before issuing `INP ON`.
3. **Fault Banner & BT Failsafe Warning:** Decodes `STAT:QUES:COND?` faults (`OVP/OCP/OPP/OTP/UVP/REV/EXT/NTC`) with one-tap `INP:PROT:CLE`, and displays an amber warning banner whenever `SYST:COMM:BT:FAIL?` is `0` over BLE.
4. **BLE Privilege Isolation:** `console.html` contains zero OTA/DFU/Web-write UI controls, `web/index.html` blocks `SYST:OTA:*`, `SYST:DFU`, `SYST:DIAG`, `SYST:WEB:BEG/DATA/FIN`, and `DIAG:*` over BLE (including `;`-chained commands), and EL15 firmware enforces USB-CDC (`chan == 0`) + `SYST:DIAG ON` + Load OFF in hardware (`-200` / `-221`).
