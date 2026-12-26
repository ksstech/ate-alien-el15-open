# Web UI & $0 iOS App Strategy

## 1. Web UI (`web/`, similar to `trio-panel-5k6w`)
A single static HTML/JS/CSS bundle (zero build step required, or lightweight Vite) that speaks the exact same **SCPI-99 / Keysight EL30000** command set over three interchangeable transports:

| Transport | Browser Support | Use Case |
| --- | --- | --- |
| **Web Serial API** | Chrome / Edge / Opera (desktop) | **Single USB-C cable** (power + native SCPI/USB-CDC, no gateway!) |
| **Web Bluetooth API** | Chrome / Edge (desktop + Android), **Bluefy** (iOS) | Wireless SCPI/BLE directly from browser |
| **WebSocket ↔ TCP bridge** | Every browser (incl. Safari) | LAN/remote control via `el15_sim` or Raspberry Pi gateway |

Because `third_party/scpi` exposes `xScpiDumpJson()`, the Web UI command catalogue and help tooltips can be auto-generated directly from `proto/el15_scpi.c`.

## 2. iOS App Without the $99/year Apple Developer Fee (Low Priority)
Three zero-cost paths in recommended order:
1. **PWA + Bluefy (Best $0 path, no re-signing):** Package the Web UI as an installable Progressive Web App; use the free **Bluefy** Web Bluetooth browser on iOS to talk directly to EL15 BLE (`6E400001..` or `FFF0`), or Safari directly against a LAN WebSocket gateway.
2. **Free Personal Team Xcode Sideloading:** Build a thin SwiftUI wrapper on macOS using a free Apple ID (requires USB re-sign every 7 days — fine for personal bench use).
3. **AltStore / SideStore:** Automates the free 7-day refresh over Wi-Fi so you don't need to plug into Xcode weekly.
