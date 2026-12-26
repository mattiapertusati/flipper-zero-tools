# Flipper Zero Security & Utility Tools

A collection of standalone **Flipper Zero** applications (`.fap`) written in **C** with the official Furi / uFBT SDK.

Every tool in this repository is built around practical workstation security, defensive passive telemetry, and low-level hardware APIs (hardware TRNG, Sub-GHz CC1101 passive RX, USB HID, RTC, and microSD Storage) without relying on external hardware modules.

## Tools Suite (v2.0)

| Application | Category | Purpose | Key Hardware & SDK APIs |
| :--- | :--- | :--- | :--- |
| [**PassForge**](./pass_forge/README.md) | Security Utility | Offline hardware-TRNG password & passphrase generator with IT/US USB HID auto-typer and RAM wiping | `furi_hal_random` (TRNG), `usb_hid`, `gui`, `notification` |
| [**Desk Macro Deck**](./desk_macro/README.md) | Productivity | 4-profile USB HID macro deck with continuous key repeat and editable SD card keymaps (`macros.txt`) | `usb_hid` (Consumer & Keyboard), `storage`, `gui` |
| [**RF Signal Hunter**](./rf_hunter/README.md) | Passive RF Telemetry | Multi-band Sub-GHz RSSI monitor (`433/868/315/915 MHz`), Auto-Scan, Auto-Freeze trigger, and RTC-timestamped SD logger | `subghz_devices` (CC1101 RX-only), `furi_hal_rtc`, `storage`, `furi_hal_speaker` |
| [**NetSOC Toolkit**](./net_soc/README.md) | Networking / SOC | IPv4 CIDR/VLSM calculator, 48+ SOC/CCNA port reference (SD-extensible), 8-bit TCP flag decoder, and hardware-TRNG flash drill | `furi_hal_random` (TRNG), `furi_hal_rtc`, `storage`, `gui` |

## Engineering & Security Highlights

* **Memory & Credential Hygiene (`PassForge`):** Uses hardware TRNG with rejection sampling to avoid modulo bias, Fisher-Yates shuffling, zero clipboard/disk persistence, and explicit RAM zeroing (`memset`) on exit.
* **Passive Telemetry Design (`RF Signal Hunter`):** Strictly receive-only (no RF transmission), with signal debouncing and structured RTC-timestamped logs ready for offline analysis or SIEM ingestion.
* **Runtime Configurability (`Desk Macro Deck`):** Parses user-defined key combinations directly from microSD storage so shortcuts can be updated without recompiling.
* **Thread-Safe UI Architecture:** All applications separate GUI rendering (`ViewPort` callbacks) from input/hardware polling via `FuriMessageQueue` and `FuriMutex`.

## Repository Structure

```text
flipper-zero-tools/
├── pass_forge/          # Hardware TRNG password generator & USB HID auto-typer
│   ├── application.fam
│   ├── pass_forge.c
│   └── README.md
├── desk_macro/          # Multi-profile USB HID macro deck with SD config
│   ├── application.fam
│   ├── desk_macro.c
│   └── README.md
├── rf_hunter/           # Passive Sub-GHz RSSI scanner, oscilloscope freeze & SD logger
│   ├── application.fam
│   ├── rf_hunter.c
│   └── README.md
├── .gitignore
├── LICENSE
└── README.md
```

## Target & Compatibility

* **Hardware:** Flipper Zero (`Target 7`)
* **Firmware:** Official Flipper Zero Firmware (`API 88.2`)
* **Menu Location:** `Apps -> Tools`
* **Build Tool:** `ufbt` (micro Flipper Build Tool)

## Building from Source

### Prerequisites

* Python 3.8+
* [`ufbt`](https://pypi.org/project/ufbt/)

```bash
pip install --upgrade ufbt
ufbt update
```

### Compile & Deploy

Clone the repository and build any application from its directory:

```bash
git clone https://github.com/mattiapertusati/flipper-zero-tools.git
cd flipper-zero-tools/pass_forge   # or desk_macro / rf_hunter
ufbt
```

The compiled binary will be generated at `dist/<app_name>.fap`.

To deploy and launch directly on a USB-connected Flipper Zero (close qFlipper first to free the serial port):

```bash
ufbt launch
```

Pre-built `.fap` binaries matching the target API version are also published in the [**Releases**](https://github.com/mattiapertusati/flipper-zero-tools/releases) section.

## Disclaimer

All tools in this repository are developed strictly for educational purposes, personal productivity, and passive diagnostics on authorized devices and environments.

## License

This project is released under the [MIT License](./LICENSE).
