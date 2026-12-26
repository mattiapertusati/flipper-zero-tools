# NetSOC Toolkit (v2.0)

Standalone **Networking & SOC Triage pocket toolkit** for Flipper Zero, designed for CCNA lab work, VLSM subnetting, rapid port reference, TCP flag inspection, and offline flash drills.

Operates 100% offline with zero external hardware required and automatically persists user state and subnet exports to the microSD card.

## Modules (4 Tabs)

### 1. `1:CIDR` / `1:VLSM` — IPv4 Subnet & VLSM Calculator
* Computes **Network ID**, **Broadcast**, **Subnet Mask**, **Wildcard Mask** (ready for Cisco ACLs / OSPF), **Usable Host Range**, and **Usable Count** (including `/31` RFC 3021 Point-to-Point and `/32` Host Route handling).
* Classifies IPv4 address scope (`RFC1918`, `CGNAT RFC6598`, `APIPA`, `Loopback`, `Multicast`, `TEST-NET`, `Public Routable`).
* **Page 3 (`VLSM`):** Step directly to the **Next / Previous subnet** by exact block size and jump across 6 common RFC1918/CGNAT lab presets.
* **SD Export:** Long-press **OK** to append a timestamped subnet breakdown to `/ext/apps_data/net_soc/subnets.txt`.

### 2. `2:PORTS` — SOC & CCNA Port Reference (48 Built-in + SD Custom)
* Filterable database of 48 security-critical and networking ports (including Kerberos, SMB, WinRM, TACACS+, IKE/IPsec, Syslog TLS, Wazuh, Splunk, and Elastic) with concise triage notes.
* **SD Extensibility:** Automatically generates `/ext/apps_data/net_soc/custom_ports.txt` on first launch (up to 16 extra custom ports, filterable under `SD`).

### 3. `3:BITS/TCP` — 8-Bit Register & TCP Flags Decoder
* Interactive 8-bit flipper (`C E U A P R S F`) displaying **DEC**, **HEX**, **OCT**, **Wildcard inverse** (`255 - byte`), and valid mask bit count (`+Nb`).
* Decodes TCP flag combinations and common reconnaissance patterns (`SYN+ACK`, `NULL Scan`, `FIN Scan`, `XMAS Scan`, `SYN+FIN Illegal`).

### 4. `4:DRILL` — Offline CCNA & SOC Flash Trainer (Hardware TRNG)
* Uses the Flipper Zero hardware TRNG (`furi_hal_random_get`) to generate endless 3-choice drills across **Subnetting**, **Ports**, and **TCP Flags** (or `MIX` mode).
* Tracks live session score, current streak, and persistent **Best Streak** saved on microSD (`state.cfg`).

## Controls

| Tab | Up / Down | Left / Right | OK (Short) | OK (Long) |
| :--- | :--- | :--- | :--- | :--- |
| **`1:CIDR` (P1/P2)** | Adjust octet / prefix (`±1`, hold `±10`) | Move field cursor | Cycle `P1 -> P2 -> P3 (VLSM)` | Save subnet to SD |
| **`1:VLSM` (P3)** | Cycle RFC1918 / Lab presets | Step Prev / Next subnet block | Back to `P1` | Save subnet to SD |
| **`2:PORTS`** | Scroll `±1` | Jump `±5` | Cycle filter (`ALL/SOC/CCNA/SD`) | Jump to top |
| **`3:BITS/TCP`** | Byte `±1` | Move bit cursor | Flip selected bit (`0/1`) | Cycle TCP/Mask presets |
| **`4:DRILL`** | Select option (`A/B/C`) | Change topic (`MIX/SUB/PRT/TCP`) | Submit answer / Next question | Reset session score |

* **Back (Short):** Switch to next tab (`1:CIDR` -> `2:PORTS` -> `3:BITS/TCP` -> `4:DRILL`).
* **Back (Long):** Save state (`state.cfg`) to microSD and exit.

## Custom Ports Format (`custom_ports.txt`)

Edit `/ext/apps_data/net_soc/custom_ports.txt` to add your own lab or enterprise ports:

```text
# Format: PORT|PROTO|SERVICE|NOTE|TAG (SOC, CCNA, or BOTH)
5601|TCP|Kibana|ELK SIEM dashboard UI|SOC
8000|TCP|SplunkWeb|Splunk analyst web UI|SOC
51820|UDP|WireGuard|Modern kernel VPN tunnel|BOTH
```

## Build & Install

```bash
cd net_soc
ufbt          # Output: dist/net_soc.fap
ufbt launch   # Deploy to /ext/apps/Tools/net_soc.fap and run
```
