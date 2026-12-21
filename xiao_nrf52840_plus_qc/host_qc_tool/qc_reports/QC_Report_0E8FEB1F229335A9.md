# QC Validation Report — XIAO nRF52840 Plus (`0E8FEB1F229335A9`)

## Unit Identity & Traceability

| Field | Value |
| :--- | :--- |
| **Timestamp (UTC)** | `2026-12-21T04:16:10Z` |
| **Overall Verdict** | **FAIL ❌** |
| **Batch ID** | `LOT01` |
| **Operator** | `Beniot Phan` |
| **Board / SKU** | `xiao_ble/nrf52840` / `102010672` |
| **QC Suite Version** | `1.0.0` |
| **FICR DEVICEID** | `0E8FEB1F229335A9` |
| **BLE Address** | `4B:81:32:02:24:0A` (RANDOM) |
| **Silicon Variant / Pkg** | `AAD0` / `QI73 (aQFN73)` |
| **QSPI JEDEC ID** | `85 60 15` |
| **Jig Loopback Mode** | `False` |
| **Total Duration** | `6378 ms` |

## Authenticity & Red-Flag Checklist

| Check | Result |
| :--- | :--- |
| FICR PART = nRF52840 | **PASS** — 0x00052840 |
| FICR PACKAGE = QI73 (0x2004) | **PASS** — 0x00002004 (QI73 (aQFN73)) |
| Memory = 256KB RAM / 1MB Flash | **PASS** — 256KB / 1024KB |
| FICR PRODTEST Completed | **PASS** — 0xBB42319F / 0xBB42319F / 0xBB42319F |
| Not Engineering Sample | **PASS** — Variant=AAD0 |
| CryptoCell AES-CCM & SHA-256 KAT | **PASS** — RFC 3610 + FIPS 180-4 |
| HW TRNG Entropy >= 7.50 | **PASS** — H=7.811, p=0.6585 |
| QSPI P25Q16H JEDEC (85 60 15) | **PASS** — JEDEC=85 60 15, size=2097152B |

## Tier Summary (Tiers 1–8)

| Tier | Module | FW Status | Host Eval | Duration (ms) | Summary |
| :---: | :--- | :---: | :---: | :---: | :--- |
| 1 | Silicon Authenticity & FICR/UICR | `PASS` | **`PASS`** | 1 | Authentic nRF52840 QI73 silicon verified |
| 2 | Clocks & Crystal PPM Drift | `PASS` | **`PASS`** | 500 | HFXO & LFXO crystal locked within datasheet PPM tolerance |
| 3 | Compute, FPU, RAM & Flash | `PASS` | **`PASS`** | 429 | 64MHz CPU, FPU, 128KB SRAM March-C-, Flash & TEMP OK |
| 4 | CryptoCell-310 & HW TRNG | `PASS` | **`PASS`** | 25 | CC310 AES-CCM, SHA-256 KAT & TRNG entropy PASSED |
| 5 | QSPI NOR Flash (P25Q16H) | `FAIL` | **`FAIL`** | 217 | FAIL: QSPI start/mid/end CRC32 anti-aliasing check failed |
| 6 | GPIO Matrix, Bus Loopbacks & SAADC | `PASS` | **`PASS`** | 533 | Standalone GPIO scan, RGB, I2S0 & SAADC OK (no jig) |
| 7 | BLE 5.x RF & TX Power Sweep | `PASS` | **`PASS`** | 4663 | BLE 2M/Coded/ExtAdv & 0/+4/+8 dBm sweep OK |
| 8 | Power, Regulators, VBAT & Sleep | `PASS` | **`PASS`** | 10 | DC-DC active, VBAT/BQ25101 OK & System OFF sleep ready |

## Detailed Metrics per Tier

### Tier 1: Silicon Authenticity & FICR/UICR

| Metric | Value |
| :--- | :--- |
| `ficr_part` | `0x00052840` |
| `ficr_variant` | `AAD0` |
| `ficr_variant_hex` | `0x41414430` |
| `ficr_package` | `0x00002004` |
| `package_name` | `QI73 (aQFN73)` |
| `ficr_ram_kb` | `256` |
| `ficr_flash_kb` | `1024` |
| `code_page_size` | `4096` |
| `code_pages` | `256` |
| `device_id` | `0E8FEB1F229335A9` |
| `device_id_valid` | `true` |
| `ble_addr` | `4B:81:32:02:24:0A` |
| `ble_addr_type` | `RANDOM` |
| `prodtest_0` | `0xBB42319F` |
| `prodtest_1` | `0xBB42319F` |
| `prodtest_2` | `0xBB42319F` |
| `prodtest_done` | `true` |
| `eng_sample_flag` | `false` |
| `uicr_pselreset0` | `0x00000012` |
| `uicr_pselreset1` | `0x00000012` |
| `uicr_approtect` | `0xFFFFFFFF` |
| `uicr_regout0` | `DEFAULT(1.8V)` |
| `power_resetreas` | `0x00000000` |

### Tier 2: Clocks & Crystal PPM Drift

| Metric | Value |
| :--- | :--- |
| `hfxo_src` | `XTAL` |
| `hfxo_running` | `true` |
| `hfxo_boot_running` | `false` |
| `hfxo_start_us` | `361` |
| `lfxo_src` | `XTAL` |
| `lfxo_running` | `true` |
| `lfxo_boot_running` | `true` |
| `lfxo_start_ms` | `0` |
| `rtc_ticks_measured` | `16384` |
| `dwt_cycles_measured` | `31999015` |
| `cross_clock_drift_ppm` | `-30.78` |
| `hfclkstat_raw` | `0x00010001` |
| `lfclkstat_raw` | `0x00010001` |

### Tier 3: Compute, FPU, RAM & Flash

| Metric | Value |
| :--- | :--- |
| `cpu_mhz` | `63.997` |
| `fpu_cpacr_enabled` | `true` |
| `fpu_cpacr_raw` | `0x00500000` |
| `fpu_time_us` | `32985` |
| `fpu_mflops` | `10.62` |
| `fpu_checksum` | `2708.687` |
| `ram_size_kb` | `128` |
| `ram_errors` | `0` |
| `ram_time_ms` | `48` |
| `flash_rw_ok` | `true` |
| `flash_crc32` | `0x9E0A29CB` |
| `flash_err_code` | `0` |
| `temp_sensor_ok` | `true` |
| `temp_idle_c` | `33.25` |
| `temp_load_c` | `33` |
| `temp_delta_c` | `-0.25` |

### Tier 4: CryptoCell-310 & HW TRNG

| Metric | Value |
| :--- | :--- |
| `cc310_dt_present` | `true` |
| `psa_init_ok` | `true` |
| `aes_ccm_kat_ok` | `true` |
| `aes_ccm_1kb_us` | `8158` |
| `sha256_kat_ok` | `true` |
| `sha256_vectors_passed` | `3` |
| `sha256_4kb_us` | `2573` |
| `trng_ok` | `true` |
| `trng_shannon_entropy` | `7.8107` |
| `trng_monobit_ones` | `4076` |
| `trng_monobit_p_value` | `0.6585` |
| `trng_repeat_blocks` | `0` |

### Tier 5: QSPI NOR Flash (P25Q16H)

| Metric | Value |
| :--- | :--- |
| `qspi_ready` | `true` |
| `jedec_id` | `85 60 15` |
| `jedec_match` | `true` |
| `flash_size_bytes` | `2097152` |
| `sector_start_ok` | `false` |
| `sector_mid_ok` | `false` |
| `sector_end_ok` | `false` |
| `crc_start` | `0xAEA4F882` |
| `crc_mid` | `0x5D4CD58B` |
| `crc_end` | `0x0F8E7016` |
| `read_mbps` | `50.96` |
| `write_kbps` | `29197.1` |
| `dpd_cycle_ok` | `true` |

### Tier 6: GPIO Matrix, Bus Loopbacks & SAADC

| Metric | Value |
| :--- | :--- |
| `jig_mode` | `false` |
| `gpio_pins_tested` | `19` |
| `gpio_stuck_count` | `0` |
| `gpio_short_count` | `0` |
| `gpio_first_fault` | `NONE` |
| `gpio_first_short` | `NONE` |
| `rgb_sequence_ok` | `true` |
| `uart0_loopback_ok` | `false` |
| `uart1_loopback_ok` | `false` |
| `spi0_loopback_ok` | `false` |
| `spi1_loopback_ok` | `false` |
| `i2s0_clk_gen_ok` | `true` |
| `i2s0_err_code` | `0` |
| `i2s0_err_stage` | `ok` |
| `saadc_read_ok` | `true` |
| `saadc_ladder_ok` | `true` |
| `ain0_mv` | `470` |
| `ain1_mv` | `567` |
| `ain2_mv` | `1225` |
| `ain3_mv` | `1723` |
| `ain4_mv` | `873` |
| `ain5_mv` | `1078` |

### Tier 7: BLE 5.x RF & TX Power Sweep

| Metric | Value |
| :--- | :--- |
| `bt_enable_ok` | `true` |
| `adv_name` | `XIAO_QC_35A9` |
| `phy_2m_supported` | `true` |
| `phy_coded_supported` | `true` |
| `ext_adv_supported` | `true` |
| `coded_adv_ok` | `true` |
| `tx_sweep_ok` | `true` |
| `tx_pwr_0_actual_dbm` | `0` |
| `tx_pwr_4_actual_dbm` | `4` |
| `tx_pwr_8_actual_dbm` | `8` |

### Tier 8: Power, Regulators, VBAT & Sleep

| Metric | Value |
| :--- | :--- |
| `dcdc_reg1_enabled` | `true` |
| `dcdc_reg0_hv_enabled` | `true` |
| `main_reg_mode` | `NORMAL` |
| `vbat_adc_ok` | `true` |
| `vbat_mv` | `4165` |
| `bq25101_charging` | `false` |
| `ichg_switch_ok` | `true` |
| `qspi_dpd_ready` | `true` |
| `wake_pin` | `D0 (P0.02 LOW)` |

## Host BLE RSSI Sweep (0 / +4 / +8 dBm)

| Target TX Power | Samples | Avg RSSI (dBm) | Min RSSI (dBm) | Max RSSI (dBm) | Status |
| :---: | :---: | :---: | :---: | :---: | :---: |
| `+0 dBm` | 22 | -69.8 | -74.0 | -64.0 | `PASS` |
| `+4 dBm` | 24 | -61.8 | -68.0 | -58.0 | `PASS` |
| `+8 dBm` | 11 | -59.5 | -63.0 | -58.0 | `PASS` |

- **Measured RSSI Delta (0 → +8 dBm):** `+10.3 dB`

## Power & Deep Sleep Verification Note

- **REG1 DC-DC Enabled:** `True`
- **Measured VBAT:** `4165 mV` (BQ25101 charging: `False`)
- **QSPI DPD Ready:** `True` | **Wake Pin:** `D0 (P0.02 LOW)`
- **System OFF Current Target:** `<= 5.0 uA` (verify externally with Nordic PPK2 after `qc sleep`)

## Raw Firmware JSON Payload

```json
{
  "cmd": "run",
  "suite_version": "1.0.0",
  "board": "xiao_ble/nrf52840",
  "sku": "102010672",
  "device_id": "0E8FEB1F229335A9",
  "jig_mode": false,
  "overall_status": "FAIL",
  "total_duration_ms": 6378,
  "tiers": [
    {
      "tier": 1,
      "name": "Silicon Authenticity & FICR/UICR",
      "status": "PASS",
      "duration_ms": 1,
      "summary": "Authentic nRF52840 QI73 silicon verified",
      "metrics": {
        "ficr_part": "0x00052840",
        "ficr_variant": "AAD0",
        "ficr_variant_hex": "0x41414430",
        "ficr_package": "0x00002004",
        "package_name": "QI73 (aQFN73)",
        "ficr_ram_kb": 256,
        "ficr_flash_kb": 1024,
        "code_page_size": 4096,
        "code_pages": 256,
        "device_id": "0E8FEB1F229335A9",
        "device_id_valid": true,
        "ble_addr": "4B:81:32:02:24:0A",
        "ble_addr_type": "RANDOM",
        "prodtest_0": "0xBB42319F",
        "prodtest_1": "0xBB42319F",
        "prodtest_2": "0xBB42319F",
        "prodtest_done": true,
        "eng_sample_flag": false,
        "uicr_pselreset0": "0x00000012",
        "uicr_pselreset1": "0x00000012",
        "uicr_approtect": "0xFFFFFFFF",
        "uicr_regout0": "DEFAULT(1.8V)",
        "power_resetreas": "0x00000000"
      }
    },
    {
      "tier": 2,
      "name": "Clocks & Crystal PPM Drift",
      "status": "PASS",
      "duration_ms": 500,
      "summary": "HFXO & LFXO crystal locked within datasheet PPM tolerance",
      "metrics": {
        "hfxo_src": "XTAL",
        "hfxo_running": true,
        "hfxo_boot_running": false,
        "hfxo_start_us": 361,
        "lfxo_src": "XTAL",
        "lfxo_running": true,
        "lfxo_boot_running": true,
        "lfxo_start_ms": 0,
        "rtc_ticks_measured": 16384,
        "dwt_cycles_measured": 31999015,
        "cross_clock_drift_ppm": -30.78,
        "hfclkstat_raw": "0x00010001",
        "lfclkstat_raw": "0x00010001"
      }
    },
    {
      "tier": 3,
      "name": "Compute, FPU, RAM & Flash",
      "status": "PASS",
      "duration_ms": 429,
      "summary": "64MHz CPU, FPU, 128KB SRAM March-C-, Flash & TEMP OK",
      "metrics": {
        "cpu_mhz": 63.997,
        "fpu_cpacr_enabled": true,
        "fpu_cpacr_raw": "0x00500000",
        "fpu_time_us": 32985,
        "fpu_mflops": 10.62,
        "fpu_checksum": 2708.687,
        "ram_size_kb": 128,
        "ram_errors": 0,
        "ram_time_ms": 48,
        "flash_rw_ok": true,
        "flash_crc32": "0x9E0A29CB",
        "flash_err_code": 0,
        "temp_sensor_ok": true,
        "temp_idle_c": 33.25,
        "temp_load_c": 33.0,
        "temp_delta_c": -0.25
      }
    },
    {
      "tier": 4,
      "name": "CryptoCell-310 & HW TRNG",
      "status": "PASS",
      "duration_ms": 25,
      "summary": "CC310 AES-CCM, SHA-256 KAT & TRNG entropy PASSED",
      "metrics": {
        "cc310_dt_present": true,
        "psa_init_ok": true,
        "aes_ccm_kat_ok": true,
        "aes_ccm_1kb_us": 8158,
        "sha256_kat_ok": true,
        "sha256_vectors_passed": 3,
        "sha256_4kb_us": 2573,
        "trng_ok": true,
        "trng_shannon_entropy": 7.8107,
        "trng_monobit_ones": 4076,
        "trng_monobit_p_value": 0.658531,
        "trng_repeat_blocks": 0
      }
    },
    {
      "tier": 5,
      "name": "QSPI NOR Flash (P25Q16H)",
      "status": "FAIL",
      "duration_ms": 217,
      "summary": "FAIL: QSPI start/mid/end CRC32 anti-aliasing check failed",
      "metrics": {
        "qspi_ready": true,
        "jedec_id": "85 60 15",
        "jedec_match": true,
        "flash_size_bytes": 2097152,
        "sector_start_ok": false,
        "sector_mid_ok": false,
        "sector_end_ok": false,
        "crc_start": "0xAEA4F882",
        "crc_mid": "0x5D4CD58B",
        "crc_end": "0x0F8E7016",
        "read_mbps": 50.96,
        "write_kbps": 29197.1,
        "dpd_cycle_ok": true
      }
    },
    {
      "tier": 6,
      "name": "GPIO Matrix, Bus Loopbacks & SAADC",
      "status": "PASS",
      "duration_ms": 533,
      "summary": "Standalone GPIO scan, RGB, I2S0 & SAADC OK (no jig)",
      "metrics": {
        "jig_mode": false,
        "gpio_pins_tested": 19,
        "gpio_stuck_count": 0,
        "gpio_short_count": 0,
        "gpio_first_fault": "NONE",
        "gpio_first_short": "NONE",
        "rgb_sequence_ok": true,
        "uart0_loopback_ok": false,
        "uart1_loopback_ok": false,
        "spi0_loopback_ok": false,
        "spi1_loopback_ok": false,
        "i2s0_clk_gen_ok": true,
        "i2s0_err_code": 0,
        "i2s0_err_stage": "ok",
        "saadc_read_ok": true,
        "saadc_ladder_ok": true,
        "ain0_mv": 470,
        "ain1_mv": 567,
        "ain2_mv": 1225,
        "ain3_mv": 1723,
        "ain4_mv": 873,
        "ain5_mv": 1078
      }
    },
    {
      "tier": 7,
      "name": "BLE 5.x RF & TX Power Sweep",
      "status": "PASS",
      "duration_ms": 4663,
      "summary": "BLE 2M/Coded/ExtAdv & 0/+4/+8 dBm sweep OK",
      "metrics": {
        "bt_enable_ok": true,
        "adv_name": "XIAO_QC_35A9",
        "phy_2m_supported": true,
        "phy_coded_supported": true,
        "ext_adv_supported": true,
        "coded_adv_ok": true,
        "tx_sweep_ok": true,
        "tx_pwr_0_actual_dbm": 0,
        "tx_pwr_4_actual_dbm": 4,
        "tx_pwr_8_actual_dbm": 8
      }
    },
    {
      "tier": 8,
      "name": "Power, Regulators, VBAT & Sleep",
      "status": "PASS",
      "duration_ms": 10,
      "summary": "DC-DC active, VBAT/BQ25101 OK & System OFF sleep ready",
      "metrics": {
        "dcdc_reg1_enabled": true,
        "dcdc_reg0_hv_enabled": true,
        "main_reg_mode": "NORMAL",
        "vbat_adc_ok": true,
        "vbat_mv": 4165,
        "bq25101_charging": false,
        "ichg_switch_ok": true,
        "qspi_dpd_ready": true,
        "wake_pin": "D0 (P0.02 LOW)"
      }
    }
  ]
}
```
