# Desk Macro Deck (v2.0)

A pocket-sized, plug-and-play **USB HID Stream Deck** for Flipper Zero featuring 4 switchable profiles, smooth key repeat on volume/navigation keys, and runtime-editable custom shortcuts stored on the microSD card.

Works out of the box on Windows, Linux, and macOS with zero host-side drivers or background agents.

## Features

* **4 Built-in & Custom Profiles:** Switch instantaneously between Media, Video Calls, PC/Dev workflows, and a user-editable Custom profile.
* **Continuous Key Repeat:** Supports `InputTypeRepeat` on volume and arrow keys for fluid adjustment when holding a button.
* **SD Card Configuration (No Recompile Needed):** Automatically creates and loads `/ext/apps_data/desk_macro/macros.txt` on startup so you can customize the `4:Custom` profile from any text editor.
* **Clean USB Handling:** Switches cleanly to `usb_hid` at launch and restores the original USB configuration on exit.

## Built-in Profiles

| Button | `1:Media` | `2:Call` (Meet / Teams) | `3:PC/Dev` (Windows) | `4:Custom` (Default SD) |
| :--- | :--- | :--- | :--- | :--- |
| **Up** | Volume + *(repeat)* | Meet Mic (`Ctrl+D`) | Task Manager (`Ctrl+Shift+Esc`) | New Tab (`Ctrl+T`) |
| **Down** | Volume - *(repeat)* | Teams Mic (`Ctrl+Shift+M`) | Show Desktop (`Win+D`) | Close Tab (`Ctrl+W`) |
| **Left** | Previous Track | Meet Cam (`Ctrl+E`) | Undo (`Ctrl+Z`) | Prev Tab (`Ctrl+Shift+Tab`) |
| **Right** | Next Track | Teams Cam (`Ctrl+Shift+O`) | Redo (`Ctrl+Y`) | Next Tab (`Ctrl+Tab`) |
| **OK (Short)** | Play / Pause | System Mute | Snipping Tool (`Win+Shift+S`) | Find (`Ctrl+F`) |
| **OK (Long)** | System Mute | Lock Screen (`Win+L`) | Lock Screen (`Win+L`) | Lock Screen (`Win+L`) |

## Controls

| Button | Action |
| :--- | :--- |
| **Up / Down / Left / Right** | Trigger mapped macro (supports hold-to-repeat on volume and arrows) |
| **OK (Short)** | Trigger center (`OK`) macro |
| **OK (Long)** | Trigger secondary (`HOLD`) macro |
| **Back (Short)** | Switch to next profile (`1:Media` -> `2:Call` -> `3:PC/Dev` -> `4:Custom`) |
| **Back (Long)** | Restore USB interface and exit |

## Customizing `macros.txt` on microSD

On first launch, the app generates `/ext/apps_data/desk_macro/macros.txt`. Edit it via qFlipper or directly on the microSD card using this format:

```ini
# Syntax: SLOT=LABEL|COMBO
# Slots: UP, DOWN, LEFT, RIGHT, OK, HOLD
# Modifiers: CTRL, SHIFT, ALT, GUI (or WIN / CMD), ALTGR
# Keys: A-Z, 0-9, F1-F12, TAB, ENTER, ESC, SPACE, DEL, UP, DOWN, LEFT, RIGHT
# Media: VOL+, VOL-, MUTE, PLAY, NEXT, PREV

UP=NewTab|CTRL+T
DOWN=ClsTab|CTRL+W
LEFT=TabPrv|CTRL+SHIFT+TAB
RIGHT=TabNxt|CTRL+TAB
OK=Find|CTRL+F
HOLD=Lock|GUI+L
```

Labels are automatically truncated to 8 characters to fit the 128×64 display cleanly.

## Build & Install

```bash
cd desk_macro
ufbt          # Output: dist/desk_macro.fap
ufbt launch   # Deploy to /ext/apps/Tools/desk_macro.fap and run
```
