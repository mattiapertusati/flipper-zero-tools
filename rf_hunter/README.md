# RF Signal Hunter (v2.0)

Standalone **passive Sub-GHz RSSI monitor, multi-band scanner, and SD telemetry logger** for Flipper Zero.

Built using the internal CC1101 transceiver (`cc1101_int`) in strict **RX-only mode**, it visualizes live signal strength on a 25 Hz scrolling graph, provides Geiger-style acoustic feedback, freezes peak captures like an oscilloscope, and logs every threshold breach to microSD with real-time clock (RTC) timestamps.

## Use Cases

* **Hardware & Keyfob Diagnostics:** Instantly verify whether a 433/868 MHz remote, sensor, or access fob is transmitting and check its relative signal strength in dBm.
* **Passive Interference Hunting:** Set a dBm threshold and sweep environments with pitch-scaled audio feedback (`700–2600 Hz`).
* **Unattended RF Activity Logging:** Leave the Flipper Zero monitoring ISM bands and review timestamped activity logs on the microSD card.

## Features

* **Multi-Band & Auto-Scan:** Fixed monitoring on `433.92`, `868.35`, `315.00`, and `915.00 MHz`, plus `AUTO SCAN` mode (`A:xxx`) that hops across all 4 bands every 120 ms and locks for 2 seconds whenever a signal crosses the threshold.
* **Live Scrolling Graph (25 Hz):** Displays 120 RSSI samples (`-105 dBm` to `-25 dBm`) with a visual dashed threshold line and live peak tracking.
* **Auto-Freeze Trigger (`AF`):** Oscilloscope-style capture that records 20 post-trigger samples after a signal hit and automatically pauses the graph for inspection.
* **Debounced RTC Logging to microSD:** Appends structured events to `/ext/apps_data/rf_hunter/rf_log.txt` using a 160 ms quiet-window debounce (preventing log flooding from pulsed OOK remotes) and 5-second chunking for continuous carriers.
* **Always-On Display:** Enforces backlight on while monitoring and cleanly restores automatic backlight and radio sleep mode on exit.

## Controls

| Button | Action |
| :--- | :--- |
| **Left / Right** | Cycle band (`433.92`, `868.35`, `315.00`, `915.00 MHz`, `AUTO SCAN`) |
| **Up / Down** | Adjust detection threshold (`-95 dBm` to `-30 dBm` in `5 dBm` steps) |
| **OK (Short)** | Manual Pause / Resume (`FREEZE`) |
| **OK (Long)** | Toggle **Auto-Freeze (`AF`)** mode (confirmed by vibration) |
| **Back (Short)** | Cycle output mode: `S+L` (Sound+Log) -> `LOG` (Silent Log) -> `SND` (Sound only) -> `MUT` (Visual only) |
| **Back (Long)** | Flush active event, put CC1101 to sleep, restore backlight, and exit |

## Log Format (`rf_log.txt`)

Events are appended to `/ext/apps_data/rf_hunter/rf_log.txt` in a clean, parser-friendly format:

```text
2026-12-26 14:22:08 | 433.92 MHz | Peak: -48 dBm | Dur: 320 ms
2026-12-26 14:25:41 | 868.35 MHz | Peak: -61 dBm | Dur: 160 ms
```

Each entry captures:
* Local RTC timestamp (`YYYY-MM-DD HH:MM:SS`)
* Active frequency band (`MHz`)
* Maximum RSSI peak reached during the transmission (`dBm`)
* Estimated transmission duration (`ms`)

## Legal & Safety Note

This application operates strictly as a **passive receiver** (`subghz_devices_set_rx`). It never enables the transmitter or emits RF signals.

## Build & Install

```bash
cd rf_hunter
ufbt          # Output: dist/rf_hunter.fap
ufbt launch   # Deploy to /ext/apps/Tools/rf_hunter.fap and run
```
