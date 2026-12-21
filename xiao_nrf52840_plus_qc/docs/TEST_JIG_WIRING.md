# Test Jig Wiring & Power Measurement Guide

- **Target:** Seeed Studio XIAO nRF52840 Plus (SKU 102010672)
- **Author:** Beniot Phan (Phan Bao Tin)

---

## 1. Loopback Test Jig Overview

```text
                    Seeed Studio XIAO nRF52840 Plus (Pogo-Pin Bed)
                 +--------------------------------------------------+
     3.3V Rail --| 3V3                                          5V  |-- (USB-C / PPK2)
                 |                                              GND |-- GND
  Ladder Tap 0 --| D0  (P0.02 / AIN0 / WAKE)    D10 (P1.15 MOSI) |--+
  Ladder Tap 1 --| D1  (P0.03 / AIN1)            D9 (P1.14 MISO) |--+ (SPI0 Loopback)
  Ladder Tap 4 --| D2  (P0.28 / AIN4)            D8 (P1.13 SCK)  |-- (TP_SPI0_SCK)
  Ladder Tap 5 --| D3  (P0.29 / AIN5)            D7 (P1.12 RX)   |--+
  Ladder Tap 2 --| D4  (P0.04 / AIN2 / SDA)      D6 (P1.11 TX)   |--+ (UART0 Loopback)
  Ladder Tap 3 --| D5  (P0.05 / AIN3 / SCL)                         |
                 |                                                  |
                 |   Extra 1.27mm SMD Castellation Pins (Bottom)    |
                 |   D11 (P0.15 I2S_SD)  --> Scope / Logic Analyzer |
                 |   D12 (P0.19 I2S_SCK) --> Expect 512 kHz BCLK    |
                 |   D13 (P1.01 I2S_WS)  --> Expect 16.0 kHz LRCK   |
                 |   D14 (P0.09 UART1_RX) <--+                       |
                 |   D15 (P0.10 UART1_TX) <--+ (UART1 Loopback)      |
                 |   D16 (P0.31 AIN7_BAT) -- Internal VBAT divider  |
                 |   D17 (P1.03 SPI1_SCK) --> TP_SPI1_SCK           |
                 |   D18 (P1.05 SPI1_MISO) <--+                     |
                 |   D19 (P1.07 SPI1_MOSI) <--+ (SPI1 Loopback)     |
                 +--------------------------------------------------+
```

---

## 2. Exact Pin-to-Pin Jig Wiring Table

| Test Function | From Pin | To Pin | Notes |
| :--- | :--- | :--- | :--- |
| **UART0 Loopback** | `D6` (`P1.11`, TX) | `D7` (`P1.12`, RX) | Direct wire (or 100 Ω series protection resistor) |
| **UART1 Loopback** | `D15` (`P0.10`, TX) | `D14` (`P0.09`, RX) | Direct wire (`P0.09`/`P0.10` configured via `&uicr { nfct-pins-as-gpios; }`) |
| **SPI0 Loopback (`&spi2`)** | `D10` (`P1.15`, MOSI) | `D9` (`P1.14`, MISO) | Full-duplex 4 MHz 32-byte PRBS verification |
| **SPI1 Loopback (`&spi1`)** | `D19` (`P1.07`, MOSI) | `D18` (`P1.05`, MISO) | Full-duplex 4 MHz 32-byte PRBS on Plus castellations |
| **I2S0 Clock Check** | `D12` (`P0.19`, SCK) / `D13` (`P1.01`, WS) | Test pads / Scope | 16 kHz stereo 16-bit: `SCK = 512 kHz`, `WS = 16 kHz` |
| **System OFF Wake Button** | `D0` (`P0.02`) | Momentary switch to `GND` | Active-low wake trigger (`NRF_GPIO_PIN_SENSE_LOW`) |
| **External VBAT Test (Optional)** | Lab PSU / 1S LiPo (3.80 V) | `BAT+` / `BAT-` pads | Verifies `P0.14` + `P0.31` divider and BQ25101 charger |

> **Important:** In **jig mode** (`--jig`), Tier 6 automatically exempts the expected loopback jumper pairs (`D6-D7`, `D9-D10`, `D14-D15`, and `D18-D19`) from the walking-0 pin-to-pin short-circuit detector.

---

## 3. 6-Channel SAADC Resistor Divider Ladder (D0–D5)

Wire seven equal `10 kΩ (1%)` resistors in series between `3.3V` and `GND` to create 6 unique ratiometric reference taps:

```text
3.300 V ---[10k]---+---[10k]---+---[10k]---+---[10k]---+---[10k]---+---[10k]---+---[10k]--- GND
                   |           |           |           |           |           |
                 Tap 5       Tap 4       Tap 3       Tap 2       Tap 1       Tap 0
                  D3          D2          D5          D4          D1          D0
                (AIN5)      (AIN4)      (AIN3)      (AIN2)      (AIN1)      (AIN0)
```

| ADC Channel | Header Pin | nRF52840 Pin | Ratio (`× 3.30 V`) | Nominal (mV) | Pass Window (±10%) |
| :---: | :---: | :---: | :---: | :---: | :---: |
| `AIN0` | `D0` | `P0.02` | `1 / 7` | `471 mV` | `424 – 518 mV` |
| `AIN1` | `D1` | `P0.03` | `2 / 7` | `943 mV` | `849 – 1037 mV` |
| `AIN2` | `D4` | `P0.04` | `3 / 7` | `1414 mV` | `1273 – 1555 mV` |
| `AIN3` | `D5` | `P0.05` | `4 / 7` | `1886 mV` | `1697 – 2075 mV` |
| `AIN4` | `D2` | `P0.28` | `5 / 7` | `2357 mV` | `2121 – 2593 mV` |
| `AIN5` | `D3` | `P0.29` | `6 / 7` | `2829 mV` | `2546 – 3112 mV` |

---

## 4. Nordic PPK2 Current Measurement Procedure (System OFF ≤ 5 µA)

1. **Disconnect USB-C** (USB VBUS keeps the regulator/USBPHY active and adds > 300 µA).
2. Configure **Nordic PPK2** in **Source Meter Mode** at `3.80 V` (connected to `BAT+` / `BAT-` pads) OR `3.30 V` (connected to `3V3` / `GND`).
3. Ensure the **jig resistor ladder is disconnected** during sleep measurement (a `70 kΩ` ladder across `3.3 V` draws `47 µA`!).
4. Run the test suite with `--enter-sleep` (or issue `qc sleep` over shell, then unplug USB-C).
5. Expected behavior on `qc sleep`:
   - BLE advertising stops.
   - Puya `P25Q16H` enters **Deep Power-Down (`0xB9`)** (~0.1–1 µA).
   - RGB LEDs off; `P0.14` (`BAT_EN`) and `P0.13` (`ICHG`) disconnected (`GPIO_DISCONNECTED`).
   - `sys_poweroff()` enters nRF52840 **System OFF** with wake armed on `D0` (`P0.02` LOW).
6. **Target Sleep Current:**
   - **PASS:** `≤ 5.0 µA` average over 10 seconds at 25 °C (typical genuine unit: `1.5 – 3.5 µA`).
   - **FAIL:** `> 5.0 µA` (investigate solder flux leakage, counterfeit P25Q16H ignoring `0xB9`, or floating/shorted GPIO).
7. Briefly pull `D0` to `GND` to confirm clean System OFF wake-up reset.
