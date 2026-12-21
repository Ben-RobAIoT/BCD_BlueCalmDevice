# Datasheet Benchmarks & Counterfeit Red-Flag Reference

- **DUT:** Seeed Studio XIAO nRF52840 Plus (SKU 102010672)
- **Reference Docs:** Nordic nRF52840 PS v1.11, Puya P25Q16H Datasheet, Seeed XIAO nRF52840 Plus Schematic
- **Author:** Beniot Phan (Phan Bao Tin)

---

## 1. Tier-by-Tier Datasheet Pass/Fail Benchmarks

| Tier | Parameter | Datasheet / Expected | PASS Criterion | WARN Criterion | FAIL Criterion |
| :---: | :--- | :--- | :--- | :--- | :--- |
| **1** | `FICR->INFO.PART` | `0x00052840` | Exact match | — | Any other value |
| **1** | `FICR->INFO.PACKAGE` | `0x00002004` (`QI73` aQFN73) | Exact match | — | Mismatch (e.g., `0x2000` QF48 remark) |
| **1** | `FICR->INFO.RAM / FLASH` | `256 KB / 1024 KB` | Exact match | — | Any smaller value |
| **1** | `FICR->PRODTEST[0..2]` | `0xBB42319F` (all 3) | All 3 equal `Done` | — | Any `NotDone` (`0xFFFFFFFF`) |
| **1** | `FICR->INFO.VARIANT` | Production rev (e.g. `AAD0`/`AAF0`) | Non-engineering rev | `AAA0` / `AAB0` / `AAAA` | — |
| **1** | `FICR->DEVICEID[0..1]` | Unique 64-bit factory ID | Non-zero, non-`0xFF..FF` | — | All `0x00` or `0xFF` |
| **2** | 32 MHz HFXO Crystal | `SRC=XTAL, STATE=RUNNING` | Locked, start ≤ 5 ms | — | Failed to lock |
| **2** | 32.768 kHz LFXO Crystal | `SRC=XTAL, STATE=RUNNING` | Locked, start ≤ 1.5 s | — | RC fallback / stopped |
| **2** | Cross-Clock Drift | `0 ppm` nominal | `|drift| ≤ 50 ppm` | `50 < |drift| ≤ 100 ppm` | `|drift| > 100 ppm` |
| **3** | CPU Core Clock (DWT) | `64.000 MHz` | `63.5 – 64.5 MHz` | — | Outside window |
| **3** | FPU (`SCB->CPACR`) | CP10/CP11 full access | Enabled, deterministic checksum | — | Disabled / NaN |
| **3** | Static SRAM March-C- | 128 KB (6-pass + addr hash) | `0 errors` | — | `≥ 1 error` |
| **3** | Internal Flash Page R/W | 4 KB erase/write/CRC32 | Exact byte & CRC32 match | — | Erase/write/verify error |
| **3** | `NRF_TEMP` Idle Die Temp | Ambient + self-heating | `10.0 – 65.0 °C` | — | Stuck / out of range |
| **4** | AES-128-CCM KAT | RFC 3610 §8 Packet Vector #1 | Exact CT + 8B MIC match | — | Mismatch / PSA error |
| **4** | SHA-256 KAT | 3 FIPS 180-4 vectors | `3 / 3` match | — | `< 3` match |
| **4** | HW TRNG Shannon Entropy | Ideal `8.00 bits/byte` (1 KB) | `≥ 7.50 bits/byte` | — | `< 7.50` |
| **4** | HW TRNG Monobit p-value | NIST SP 800-22 | `p ≥ 0.001`, `0` repeats | — | `p < 0.001` or repeat block |
| **5** | QSPI JEDEC ID | `0x85 0x60 0x15` (P25Q16H) | Exact match | — | Any mismatch |
| **5** | QSPI Capacity | `2,097,152 bytes` (16 Mbit) | Exact match | — | Aliasing / wrong size |
| **5** | Quad R/W Anti-Aliasing | Start (`0x000000`), Mid (`0x100000`), End (`0x1FF000`) | All 3 CRC32 match | — | Any mismatch |
| **5** | QSPI Sequential Read | Quad `read4io` (64 KB bench) | `≥ 2.0 MB/s` | `< 2.0 MB/s` | Read failure |
| **5** | QSPI Deep Power-Down | `0xB9` suspend → `0xAB` resume | JEDEC matches after wake | — | Wake / JEDEC error |
| **6** | 20-GPIO Matrix Scan | `D0–D19` (excl. `D16` VBAT) | `0` stuck, `0` shorts | — | Any stuck rail / short |
| **6** | UART0 / UART1 / SPI0 / SPI1 | 32 B PRBS loopback (`--jig`) | Exact match | — | Mismatch / timeout |
| **6** | I2S0 Clock Gen | `D11/D12/D13` 16 kHz stereo | Clean start & drain | — | Driver/DMA error |
| **6** | 6-Ch SAADC Ladder | `D0–D5` (`--jig` mode) | All within ±10% nominal | — | Out of window |
| **7** | BLE 5.x Features | 2M PHY, Coded PHY, Ext Adv | All 3 bits set | — | Any missing |
| **7** | TX Power Sweep | `0 / +4 / +8 dBm` | Controller reports exact dBm | — | Command error / mismatch |
| **7** | Host BLE RSSI Sweep | `bleak` scan at ~0.5–1 m | `0≥-88`, `+4≥-84`, `+8≥-80 dBm` | Delta `< +2 dB` | Missing / below floor |
| **8** | REG1 DC-DC Converter | `NRF_POWER->DCDCEN == 1` | Enabled | — | Disabled (`0`) |
| **8** | VBAT SAADC (`P0.14`/`P0.31`) | `1M / 510k` divider | ADC OK; `2.5–4.5 V` if battery | Outside `2.5–4.5 V` | ADC read failure |
| **8** | BQ25101 `CHG` / `ICHG` | `P0.17` / `P0.13` | Readable & toggleable | — | GPIO error |
| **8** | System OFF Current | PPK2 after `qc sleep` | `≤ 5.0 µA` | — | `> 5.0 µA` |

---

## 2. Counterfeit, Remarked Silicon & Assembly Defect Red Flags

| Symptom / Test Result | Likely Root Cause | Action |
| :--- | :--- | :--- |
| `FICR->INFO.PART != 0x00052840` or `RAM/FLASH != 256/1024` | Remarked nRF52832/nRF52833/nRF52820 or clone die | **REJECT LOT** — Quarantine immediately |
| `FICR->PRODTEST[0..2] != 0xBB42319F` | Bypassed factory test / pulled or scraped die | **REJECT UNIT** — High counterfeit risk |
| `FICR->INFO.VARIANT` = `AAA0` / `AAB0` | Early engineering sample (unfixed silicon errata) | **HOLD** — Not approved for production |
| `LFXO` stays on `RC` or `|drift| > 100 ppm` | Missing/cracked 32.768 kHz crystal or bad load caps | Inspect/rework Y2 crystal area |
| `TRNG` entropy `< 7.50` or repeated 8-byte blocks | Faulty/spoofed RNG or bypassed hardware entropy | **REJECT** — Security compromise |
| `QSPI JEDEC != 85 60 15` | Substituted flash vendor/size (e.g., Winbond/GD/1 MB) | **HOLD** — BOM substitution |
| QSPI mid/end CRC32 fails after writing start+mid+end | Address-wrapped smaller counterfeit flash die | **REJECT LOT** — Fake capacity flash |
| `GPIO` stuck LOW/HIGH or short reported | Solder bridge under aQFN73 or castellation pad | X-ray / microscope inspection |
| `RSSI` at +8 dBm ≤ +0 dBm (or below −85 dBm) | Damaged ceramic antenna / missing RF matching comp. | Inspect antenna feed & C/L matching |
| System OFF current `> 10 µA` | QSPI ignoring `0xB9` DPD, flux contamination, or ESD leak | Clean flux, re-measure, check P25Q16H |
