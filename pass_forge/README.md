# PassForge (v2.0)

Offline hardware-TRNG password and passphrase generator for Flipper Zero with built-in **USB HID auto-typing** supporting both **Italian QWERTY** and **US QWERTY** keyboard layouts.

Designed for scenarios where you need high-entropy credentials on clean OS installs, locked-down workstations, BIOS/UEFI screens, or network appliances without touching the host clipboard.

## Features

* **Hardware Entropy Without Modulo Bias:** Samples directly from the Flipper Zero hardware TRNG (`furi_hal_random_get()`) using rejection sampling and Fisher-Yates shuffling.
* **4 Generation Modes:**
  * `Forte` (Strong): Guaranteed lowercase, uppercase, digits, and symbols (`!@#$%&*()+?=-_`).
  * `Alfanum`: Alphanumeric only.
  * `PIN`: Pure numeric (`0-9`).
  * `Frase` (Passphrase): 2 to 4 Italian ASCII words separated by `-` with a random 2-digit number (`10-99`).
* **Anti-Ambiguity Display:** Excludes visually confusing characters (`0`, `O`, `1`, `l`, `I`) in Strong and Alphanumeric modes and groups output in 4-character blocks for error-free manual reading.
* **Dual Keyboard Layout (`IT` / `US`) + Optional Enter:** Native Italian QWERTY scancode mapping (including `AltGr` combinations for `@` and `#`), switchable on the fly to US layout with optional trailing `Enter`.
* **Zero Persistence & RAM Wiping:** Never writes credentials to the microSD card or host clipboard; wipes sensitive buffers in memory (`memset`) on exit and restores the previous USB interface.

## Controls

| Button | Action |
| :--- | :--- |
| **Left / Right** | Switch mode (`Forte`, `Alfanum`, `PIN`, `Frase`) and regenerate |
| **Up / Down** | Change length (`6`, `12`, `16`, `20` chars, or `2–4` words in `Frase` mode) |
| **OK (Short)** | Generate a new credential |
| **OK (Long)** | Auto-type current credential over USB HID |
| **Back (Short)** | Cycle keyboard mode (`IT` -> `IT+E` -> `US` -> `US+E`) |
| **Back (Long)** | Wipe RAM, restore USB mode, and exit |

> **Display Indicators:** Top-right shows the active keyboard profile and USB state (e.g., `IT USB` or `US+E OFF`). `+E` appends a `Return` keypress after typing.

## Security Notes

* **Strong Mode (`16–20` chars):** Recommended for accounts, system credentials, and service passwords.
* **Passphrase Mode (`Frase`):** Uses a compact built-in 64-word list (6 bits per word) intended for quick human-readable credentials (e.g., guest Wi-Fi or temporary local setups), not as a replacement for full Diceware master passphrases.

## Build & Install

```bash
cd pass_forge
ufbt          # Output: dist/pass_forge.fap
ufbt launch   # Deploy to /ext/apps/Tools/pass_forge.fap and run
```
