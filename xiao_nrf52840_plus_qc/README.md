# XIAO nRF52840 Plus — Authenticity & QC Validation Suite

![Platform](https://img.shields.io/badge/MCU-Nordic%20nRF52840-00A9CE)
![Board](https://img.shields.io/badge/Board-Seeed%20XIAO%20nRF52840%20Plus-8CC63F)
![SDK](https://img.shields.io/badge/nRF%20Connect%20SDK-v3.4.3%20(Zephyr%204.4.2)-blue)
![Language](https://img.shields.io/badge/Firmware-C11%20(Zero--Heap)-orange)
![Host](https://img.shields.io/badge/Host%20Runner-Python%203%20%7C%20Bleak%20%7C%20Rich-yellow)

Hệ thống kiểm định phần cứng và xác minh silicon chính hãng (**Production QC Bench**) cho module **Seeed Studio XIAO nRF52840 Plus (SKU 102010672)**.

Dự án được xây dựng nhằm giải quyết bài toán kiểm tra đầu vào (**IQC**) cho các dự án sử dụng số lượng lớn module XIAO nRF52840 Plus: xác minh đúng die silicon chính hãng Nordic Semiconductor (tránh hàng re-mark/hàng lỗi), khai thác tối đa năng lực phần cứng của dòng nRF52840 (Cortex-M4F, CryptoCell-310, QSPI 2 MB, BLE 5.x +8 dBm, 20 chân GPIO bản Plus), và tự động xuất biên bản kiểm định truy xuất theo từng mã `DEVICEID`.

- **Tác giả:** Beniot Phan (Phan Bảo Tín)
- **Phiên bản bộ test:** `v1.0.0`
- **Trạng thái:** Đã kiểm chứng thực tế trên phần cứng thật (**8/8 Tier PASS**)

---

## 1. Kiến trúc hệ thống

Hệ thống vận hành theo mô hình **2 lớp tách biệt**, tối ưu cho tốc độ kiểm định hàng loạt qua **cáp USB-C duy nhất** (không cần hàn dây SWD lên từng board):

- **Firmware QC nhúng (`firmware/` — nRF Connect SDK / Zephyr RTOS):**
  - Biên dịch chuẩn **C11 Zero-Heap** (không dùng `malloc`/`k_malloc`, cấp phát hoàn toàn tĩnh).
  - Xuất trực tiếp file `zephyr.uf2` (địa chỉ nạp `0x27000`), tương thích hoàn toàn với UF2 Bootloader gốc của Seeed Studio.
  - Cấu hình `&uicr { nfct-pins-as-gpios; };` trong `boards/xiao_ble.overlay` (tương đương `CONFIG_NFCT_PINS_AS_GPIOS=y` trên các bản NCS cũ) để mở khóa vĩnh viễn cặp chân `P0.09` (`D14`) và `P0.10` (`D15`) thành GPIO/UART1 tiêu chuẩn (đã loại bỏ hoàn toàn stack NFC không cần thiết).
  - Giao tiếp qua **USB CDC-ACM** tích hợp **Zephyr Shell**, xuất dữ liệu kiểm định dạng JSON có dấu phân tách (`<<<QC_JSON_START>>> ... <<<QC_JSON_END>>>`).
- **Host QC Automation Runner (`host_qc_tool/` — Python CLI):**
  - Tự động dò cổng `COM` của XIAO, hỗ trợ tự động nạp file `.uf2` khi phát hiện ổ đĩa bootloader.
  - Điều khiển firmware chạy toàn bộ 8 tầng test, đồng thời dùng Bluetooth trên máy tính (`bleak`) quét và xác thực công suất phát RF thực tế ở 3 mức `0 dBm` / `+4 dBm` / `+8 dBm`.
  - Đối chiếu ngưỡng datasheet (`thresholds.json`), hiển thị bảng kết quả trực quan bằng `rich`, xuất biên bản riêng từng chip (`QC_Report_<DEVICEID>.md`) và ghi nối vào sổ theo dõi cả lô (`batch_qc_summary.csv`).

### Cấu trúc thư mục dự án

```text
xiao_nrf52840_plus_qc/
├── README.md
├── docs/
│   ├── TEST_JIG_WIRING.md          # Hướng dẫn đấu nối Jig Loopback & đo dòng sleep
│   └── DATASHEET_BENCHMARKS.md     # Bảng thông số chuẩn datasheet & dấu hiệu chip giả
├── firmware/
│   ├── CMakeLists.txt
│   ├── Kconfig                     # Tùy chỉnh cấu hình bộ test
│   ├── prj.conf                    # Cấu hình NCS (USB CDC-ACM, Shell, BLE 5.x, QSPI, PSA Crypto, SAADC)
│   ├── boards/
│   │   └── xiao_ble.overlay        # Devicetree overlay mở rộng đầy đủ 9 chân SMD của bản Plus
│   └── src/
│       ├── main.c                  # Khởi tạo USB CDC-ACM, Zephyr Shell & xuất JSON
│       ├── qc_types.h              # Cấu trúc kết quả thống nhất & bộ format JSON tĩnh
│       └── tests/
│           ├── test_silicon.c/.h   # Tầng 1: Thanh ghi FICR/UICR & nhận diện silicon
│           ├── test_clocks.c/.h    # Tầng 2: Thạch anh ngoài HFXO 32MHz & LFXO 32.768kHz
│           ├── test_compute.c/.h   # Tầng 3: CPU 64MHz, FPU, 128KB SRAM March-C, Flash nội & TEMP
│           ├── test_security.c/.h  # Tầng 4: CryptoCell-310 (AES-CCM, SHA-256) & HW TRNG
│           ├── test_qspi.c/.h      # Tầng 5: QSPI NOR Flash P25Q16H (JEDEC, CRC32, DPD)
│           ├── test_io_matrix.c/.h # Tầng 6: 20-GPIO, RGB LED, I2S0, SAADC & Jig Loopback
│           ├── test_rf_ble.c/.h    # Tầng 7: BLE 5.x (2M/Coded PHY, ExtAdv, 0/+4/+8 dBm)
│           └── test_power.c/.h     # Tầng 8: DC-DC, VBAT ADC, BQ25101 & System OFF sleep
└── host_qc_tool/
    ├── requirements.txt            # pyserial, bleak, rich
    ├── thresholds.json             # Ngưỡng chấm điểm PASS/FAIL theo datasheet
    ├── qc_runner.py                # CLI kiểm định tự động + BLE RSSI sweep
    ├── report_generator.py         # Xuất báo cáo Markdown & CSV theo lô
    └── qc_reports/                 # Thư mục lưu báo cáo xuất ra tự động
```

---

## 2. Bản đồ chân phần cứng (XIAO nRF52840 Plus)

Overlay `boards/xiao_ble.overlay` ánh xạ trọn vẹn cả **11 chân tiêu chuẩn** và **9 chân castellation mặt đáy** đặc trưng của bản Plus:

| Nhóm chân | Ký hiệu | Chân nRF52840 | Chức năng kiểm định |
| :--- | :--- | :--- | :--- |
| **Header chuẩn (D0–D5)** | `D0–D5` | `P0.02`, `P0.03`, `P0.28`, `P0.29`, `P0.04`, `P0.05` | GPIO scan, 6 kênh SAADC (`AIN0–AIN5`), I2C0 (`D4/D5`) |
| **Header chuẩn (D6–D10)** | `D6–D10` | `P1.11`, `P1.12`, `P1.13`, `P1.14`, `P1.15` | UART0 (`D6/D7`), SPI0 (`D8/D9/D10`) |
| **Castellation Plus (D11–D13)** | `D11–D13` | `P0.15`, `P0.19`, `P1.01` | I2S0 (`SDOUT`, `SCK_M`, `LRCK_M`) & GPIO scan |
| **Castellation Plus (D14–D15)** | `D14–D15` | `P0.09`, `P0.10` | UART1 (`RX/TX`) & GPIO scan (đã tắt NFC) |
| **Castellation Plus (D16)** | `D16` | `P0.31` | SAADC `AIN7` đọc điện áp pin VBAT (qua cầu chia `1MΩ / 510kΩ`) |
| **Castellation Plus (D17–D19)** | `D17–D19` | `P1.03`, `P1.05`, `P1.07` | SPI1 (`SCK`, `MISO`, `MOSI`) & GPIO scan |
| **Ngoại vi nội mạch** | LED / Nguồn | `P0.26`/`P0.30`/`P0.06` (RGB), `P0.17` (`CHG`), `P0.14` (`BAT_EN`), `P0.13` (`ICHG`) | Quét LED 3 màu, kích hoạt đo pin, kiểm tra IC sạc BQ25101 |
| **Bộ nhớ ngoài** | QSPI | Puya `P25Q16H` (2 MB NOR Flash) | Bus Quad-SPI 4-lane, JEDEC ID `85 60 15` |

---

## 3. Chi tiết 8 tầng kiểm định & Tiêu chí PASS/FAIL

| Tầng | Hạng mục | Cơ chế kiểm định | Tiêu chí PASS chuẩn Datasheet | Dấu hiệu chip giả / Lỗi QC |
| :---: | :--- | :--- | :--- | :--- |
| **1** | **Silicon Authenticity** | Đọc trực tiếp thanh ghi `NRF_FICR` & `NRF_UICR` | `PART=0x00052840`, `PACKAGE=0x00002004` (`QI73`), 256 KB RAM / 1 MB Flash, `PRODTEST` hoàn tất, không phải Engineering Sample | Sai mã `PART`, RAM/Flash thấp hơn hoặc `DEVICEID` toàn `0x00`/`0xFF` |
| **2** | **Clocks & PPM Drift** | Bật cưỡng bức HFXO 32 MHz & LFXO 32.768 kHz; đối chiếu chéo bằng RTC và `DWT->CYCCNT` | Cả 2 nguồn khóa đúng `XTAL` (không rơi về `RC`); sai số lệch tần số trong ngưỡng `±50 ppm` | Timeout khởi động thạch anh (hỏng hàn tinh thể), trôi nhịp RF |
| **3** | **Compute, FPU, RAM & Flash** | Đo xung bằng DWT, nhân ma trận FPU, test 128 KB SRAM March-C-, ghi/xóa 1 page Flash nội (4 KB), đọc `NRF_TEMP` | Xung thực ~64 MHz (`±0.5 MHz`), `SCB->CPACR` bật CP10/CP11, FPU đạt `> 10 MFLOPS`, 0 lỗi bit RAM, CRC32 Flash khớp 100% | Xung bị hạ thấp, lỗi bit SRAM, lỗi Flash nội hoặc quá nhiệt |
| **4** | **CryptoCell-310 & TRNG** | Chạy NIST Known-Answer Tests (`AES-128-CCM`, `SHA-256`) qua PSA Crypto & thu 1 KB từ HW TRNG | 100% vector KAT khớp; Shannon Entropy `≥ 7.50 bits/byte`, Monobit test đạt chuẩn (`p ≥ 0.001`) | Thiếu phần cứng CC310 (chip cấp thấp re-mark), entropy giả lập thấp |
| **5** | **External QSPI Flash** | Đọc JEDEC ID `P25Q16H`, xóa/ghi/đọc kiểm CRC32 tại 3 vùng (đầu–giữa–cuối 2 MB), test chu trình Deep Power-Down (`0xB9`) | JEDEC ID `85 60 15`, dung lượng `2,097,152 B`, CRC32 cả 3 vùng khớp 100%, vào/thoát DPD thành công | JEDEC `00`/`FF` (hở mạch QSPI), lỗi sector hoặc flash dung lượng ảo |
| **6** | **GPIO, I2S, SAADC & Bus** | Phát xung `I2S0`, quét Pull-Up/Pull-Down & chạm chập cặp chân trên 19 GPIO, nháy RGB, đọc 6 kênh SAADC (+ Loopback `UART0/1`, `SPI0/1` khi có Jig) | 0 chân kẹt mức logic, 0 cặp chạm chập, `I2S0` & SAADC hoạt động ổn định | Liệt chân castellation `D11–D19`, chạm mass/VCC do lỗi hàn QFN |
| **7** | **BLE 5.x RF & RSSI Sweep** | Bật Extended Adv, 2M PHY, Coded PHY (125 kbps); quét TX Power `0 / +4 / +8 dBm`; PC đo RSSI thực tế qua `bleak` | Hỗ trợ đủ 2M/Coded/ExtAdv; RSSI tăng tuyến tính theo bậc công suất (chênh lệch `0 → +8 dBm` đạt ~6–10 dB) | RSSI cực yếu (đứt anten gốm/lỗi mạch matching RF), không lên được `+8 dBm` |
| **8** | **Power, VBAT & Deep Sleep** | Kiểm tra bộ hạ áp DC-DC (`REG0`/`REG1`), kéo `P0.14` đọc VBAT qua `P0.31`, đọc trạng thái sạc BQ25101, sẵn sàng System OFF | DC-DC đang bật, đọc áp VBAT hợp lệ, chuyển `ICHG` OK, hỗ trợ `qc sleep` đưa QSPI vào DPD và MCU vào System OFF | Hỏng mạch chia áp pin, lỗi IC sạc hoặc rò dòng ngủ sâu `> 5 µA` |

---

## 4. Hướng dẫn cài đặt và sử dụng chi tiết

### Yêu cầu môi trường
- **Phần cứng:** Module Seeed Studio XIAO nRF52840 Plus, cáp USB-C truyền dữ liệu, máy tính có Bluetooth (BLE).
- **Phần mềm biên dịch firmware:** VS Code + Extension **nRF Connect for VS Code**, **nRF Connect SDK v3.4.3** (Zephyr v4.4.2) và Toolchain đi kèm.
- **Phần mềm chạy QC trên PC:** Python 3.10+.

### Bước 1: Clone dự án và Build Firmware

#### Cách A — Dùng giao diện nRF Connect trong VS Code (Khuyến nghị)
1. Mở VS Code → vào tab **nRF Connect** → chọn **Open an existing application** → trỏ vào thư mục `xiao_nrf52840_plus_qc/firmware`.
2. Nhấn **Add build configuration** và cấu hình chính xác các trường sau:
   - **SDK & Toolchain:** `nRF Connect SDK v3.4.3`
   - **Board target:** `xiao_ble/nrf52840`
   - **Base configuration files:** `prj.conf`
   - **Base Devicetree overlays:** `boards/xiao_ble.overlay`
   - **Lưu ý quan trọng:** Để trống dòng **Extra Devicetree overlays** (không gắn trùng `boards/xiao_ble.overlay` ở cả 2 mục).
3. Bấm **Generate and Build**.

#### Cách B — Dùng dòng lệnh (`west build`) trong nRF Connect Terminal
```powershell
cd xiao_nrf52840_plus_qc/firmware
west build -p always -b xiao_ble/nrf52840 -- -DCONF_FILE="prj.conf" -DDTC_OVERLAY_FILE="boards/xiao_ble.overlay"
```

#### Kiểm tra kết quả Build thành công
Cuối log biên dịch sẽ báo dung lượng bộ nhớ và đường dẫn file `.uf2`:
```text
Memory region         Used Size  Region Size  %age Used
           FLASH:      289984 B       788 KB     35.94%
             RAM:      234404 B       256 KB     89.42%
Converted to uf2, output size: 580096, start address: 0x27000
Wrote 580096 bytes to zephyr.uf2
```
*(Dung lượng RAM ~89% là thiết kế chủ đích do cấp phát tĩnh mảng 128 KB phục vụ bài test lỗi bit SRAM March-C-).*

File đầu ra nằm tại:
```text
firmware/build/firmware/zephyr/zephyr.uf2
```

### Bước 2: Nạp Firmware qua USB-C (UF2 Bootloader)

Không cần dùng mạch nạp J-Link/SWD (không bấm nút Flash trong VS Code):
1. Cắm cáp USB-C kết nối XIAO nRF52840 Plus với máy tính.
2. **Nhấn đúp nhanh 2 lần** nút Reset nhỏ trên board.
3. Trong File Explorer sẽ xuất hiện một ổ đĩa USB mới (tên `XIAO-SENSE` hoặc `XIAO-BLE`).
4. Copy file `zephyr.uf2` và dán thẳng vào ổ đĩa đó.
5. Ổ đĩa sẽ tự động ngắt kết nối, board tự khởi động lại sang cổng **USB Serial Device (`COMx`)**.

> **Lưu ý lần nạp đầu tiên trên module mới:** Do bật `nfct-pins-as-gpios;` trong Devicetree `&uicr`, firmware sẽ ghi thanh ghi `UICR->NFCPINS` và tự reset thêm 1 nhịp trong ~2 giây đầu. Đèn LED trên board sẽ tắt im (chỉ nháy RGB khi chạy bài test Tầng 6) — đây là trạng thái bình thường.

### Bước 3: Cài đặt công cụ Host QC Runner (Python)

Mở Terminal / PowerShell tại thư mục `host_qc_tool`:
```powershell
cd xiao_nrf52840_plus_qc/host_qc_tool
pip install -r requirements.txt
```

### Bước 4: Chạy kiểm định tự động

1. Bật **Bluetooth** trên máy tính.
2. Đặt board XIAO trên bề mặt cách điện (không đặt trên vỏ kim loại), cách laptop khoảng **30 cm**.
3. Đóng mọi phần mềm Serial Monitor đang mở để tránh chiếm cổng `COM`.
4. Chạy lệnh tương ứng với nhu cầu kiểm định:

- **Chế độ 1 — Test độc lập không cần Jig (Mặc định):**
  ```powershell
  python qc_runner.py --batch-id LOT01 --operator "Beniot Phan"
  ```
- **Chế độ 2 — Tự động nạp `.uf2` và chạy test liên hoàn (dùng cho test cả lô):**
  Đặt board vào chế độ bootloader (nhấn đúp Reset) rồi chạy:
  ```powershell
  python qc_runner.py --uf2 ..\firmware\build\firmware\zephyr\zephyr.uf2 --batch-id LOT01 --operator "Beniot Phan"
  ```
- **Chế độ 3 — Test toàn diện trên Jig Loopback:**
  ```powershell
  python qc_runner.py --jig --batch-id LOT01 --operator "Beniot Phan"
  ```

#### Bảng tổng hợp các tham số CLI của `qc_runner.py`

| Tham số | Mô tả |
| :--- | :--- |
| `--port COMx` | Chỉ định đích danh cổng Serial (bỏ qua nếu muốn tự động dò) |
| `--baud 115200` | Tốc độ baud (mặc định `115200`) |
| `--uf2 <path>` | Tự động copy file `zephyr.uf2` vào ổ đĩa bootloader trước khi test |
| `--jig` | Bật chế độ kiểm định chặt Loopback `UART0/1`, `SPI0/1` và thang áp SAADC |
| `--skip-ble` | Bỏ qua bước quét BLE RSSI trên máy tính (khi PC không có Bluetooth) |
| `--enter-sleep` | Gửi lệnh `qc sleep` sau khi test xong để đo dòng ngủ sâu System OFF |
| `--batch-id <ID>` | Gắn mã lô hàng vào biên bản và file CSV |
| `--operator <NAME>` | Gắn tên người thực hiện kiểm định |
| `--thresholds <path>` | Đường dẫn file `thresholds.json` tùy chỉnh |
| `--output-dir <path>` | Thư mục lưu file báo cáo `.md` và `.csv` |
| `--dry-run-json <file>` | Chấm điểm lại từ file JSON có sẵn không cần kết nối phần cứng |

#### Lệnh Zephyr Shell thủ công (tùy chọn debug qua Serial Monitor)

Nếu mở cổng `COMx` trực tiếp bằng PuTTY / Serial Monitor, bạn có thể gõ các lệnh sau:
- `qc run --nojig` — Chạy 8 tầng test ở chế độ standalone và in JSON.
- `qc run --jig` — Chạy 8 tầng test kèm loopback.
- `qc ble_tx 8` — Phát BLE Advertising cố định ở công suất `+8 dBm` (nhận `0`, `4`, `8`, `coded`, `off`).
- `qc sleep` — Đưa Flash ngoài `P25Q16H` vào Deep Power-Down và đưa MCU vào chế độ System OFF (đánh thức bằng nút Reset hoặc kéo `D0`/`P0.02` xuống mức `LOW`).

---

## 5. Kết quả thực nghiệm trên mẫu chuẩn (Golden Sample)

Kết quả chạy thực tế trên module Seeed Studio XIAO nRF52840 Plus (`DEVICEID: F9C90B6D966862B4`, chế độ `--nojig`, xem báo cáo gốc tại [QC_Report_F9C90B6D966862B4.md](host_qc_tool/qc_reports/QC_Report_F9C90B6D966862B4.md)):

| Tầng | Hạng mục kiểm định | Thông số thực đo | Thời gian | Kết quả |
| :---: | :--- | :--- | :---: | :---: |
| **1** | Silicon Authenticity | `PART=0x00052840`, `VARIANT=AAD0` (Rev 3), `PACKAGE=QI73`, 256 KB RAM / 1024 KB Flash, `PRODTEST=0xBB42319F` | 1 ms | **PASS** |
| **2** | Clocks & PPM Drift | HFXO XTAL khởi động `369 µs`, LFXO XTAL OK, độ lệch chéo `-37.16 ppm` | 501 ms | **PASS** |
| **3** | Compute, FPU, RAM & Flash | CPU `63.997 MHz`, FPU `10.62 MFLOPS` (`CPACR=0x00500000` OK), 0 lỗi bit trên 128 KB SRAM (`47 ms`), Flash nội CRC32 OK, `TEMP=31.25 °C` | 428 ms | **PASS** |
| **4** | CryptoCell-310 & TRNG | AES-128-CCM 1 KB (`8158 µs`), SHA-256 4 KB (`2573 µs`), TRNG Shannon Entropy `7.8147` (`p = 0.4263`) | 24 ms | **PASS** |
| **5** | QSPI Flash (`P25Q16H`) | JEDEC `85 60 15`, 2 MB, CRC32 đầu/giữa/cuối khớp 100%, Quad Read `50.96 MB/s`, DPD OK | 221 ms | **PASS** |
| **6** | GPIO, `I2S0` & SAADC | 19/19 chân sạch lỗi (`0` stuck, `0` short), RGB LED OK, `I2S0` clock gen OK, 6 kênh SAADC OK | 533 ms | **PASS** |
| **7** | BLE 5.x RF & RSSI Sweep | 2M PHY + Coded PHY + ExtAdv OK; RSSI thực đo: `+0 dBm` (`-66.7 dBm`) → `+4 dBm` (`-63.6 dBm`) → `+8 dBm` (`-60.0 dBm`), delta `+6.7 dB` | 4663 ms | **PASS** |
| **8** | Power, VBAT & Sleep | DC-DC REG0/REG1 bật, VBAT ADC OK (`3739 mV`), BQ25101 & `ICHG` OK, QSPI DPD + System OFF ready | 10 ms | **PASS** |

- **Tổng thời gian chạy toàn bộ 8 tầng:** `6.381 s` (~6.4 giây)
- **Kết luận tổng thể:** **`OVERALL QC VERDICT: PASS`**
- **Đầu ra tự động:** `qc_reports/QC_Report_F9C90B6D966862B4.md` và cập nhật tự động 1 dòng truy xuất vào `qc_reports/batch_qc_summary.csv`.

---

## 6. Nhật ký kỹ thuật & Các lỗi đặc thù đã xử lý trên NCS v3.4.3

Trong quá trình triển khai trên **nRF Connect SDK v3.4.3 (Zephyr 4.4.2)**, dự án đã giải quyết 4 vấn đề quan trọng để tránh báo lỗi giả (*false positive*):

1. **Xung đột Linker thư viện NFC (`libnfc_t2t.a`):** Loại bỏ hoàn toàn `CONFIG_NFC_*` và cấu hình `&uicr { nfct-pins-as-gpios; };` trong `boards/xiao_ble.overlay` (tương đương `CONFIG_NFCT_PINS_AS_GPIOS=y` trên các bản NCS cũ), vừa giải quyết lỗi `libnfc_t2t.a`, vừa mở khóa trọn vẹn `D14/D15` thành GPIO/UART1.
2. **Cơ chế Lazy FPU & Privileged-only `SCB->CPACR` trên Zephyr 4.4:** Trên Zephyr 4.4 (khi tắt `CONFIG_USERSPACE`), kernel bật CP10/CP11 ở chế độ Privileged-only (`0x00500000`) thay vì Full-access (`0x00F00000`) và chỉ bật sau lệnh float đầu tiên. `test_compute.c` đã bật `CONFIG_FPU_SHARING=y`, gọi `k_float_enable()` + chạy tính toán FPU trước khi kiểm tra cả hai mức `0x1` (privileged) và `0x3` (full-access), đồng thời xuất `fpu_cpacr_raw` để truy xuất.
3. **Thứ tự cô lập ngoại vi `I2S0` và quét 19 GPIO:** Chân `D11` (`P0.15`) bị báo kẹt mức `LOW` và gây dây chuyền 11 lỗi chạm chập giả nếu `I2S0` chưa được dừng/cô lập trước bước quét GPIO. Giải pháp: chạy test phát xung `I2S0` **trước** bước quét GPIO theo đúng chuẩn `i2s_nrfx` Zephyr 4.4 (`I2S_OPT_BIT_CLK_CONTROLLER | I2S_OPT_FRAME_CLK_CONTROLLER`, nạp trước 2 block `128 B` qua `i2s_write()` trước khi `I2S_TRIGGER_START`), sau đó `DROP` + `PM_DEVICE_ACTION_SUSPEND` + tắt `NRF_I2S->ENABLE`/`PSEL` trước khi quét GPIO, đồng thời loại trừ `D16` (`P0.31`, đã nối cứng cầu chia áp pin) và bỏ qua chân stuck (`stuck_mask`) trong vòng lặp quét chạm chập cặp chân.
4. **Trùng lặp Devicetree Overlay trong VS Code:** Tránh chọn cùng file `boards/xiao_ble.overlay` ở cả **Base** và **Extra Devicetree overlays** khi tạo Build Configuration.

---

## 7. Giới hạn của chế độ Standalone & Lộ trình nâng cấp QC lô lớn

Chế độ `--nojig` đã đủ để xác minh 100% chip chính hãng và lọc lỗi nội tại die silicon, nhưng để kiểm định sản xuất hàng loạt (số lượng hàng chục đến hàng trăm module), khuyến nghị triển khai tiếp giai đoạn 2:

- **Chế tạo Test Jig kim Pogo-pin (`--jig`):** Nối tự động loopback `UART0`, `UART1`, `SPI0`, `SPI1`, gắn cố định 1 thiết bị I2C lên `D4/D5`, mạch chia áp 6 mức cho SAADC (`D0–D5`) và khung gá in 3D cố định khoảng cách anten 30 cm giúp ổn định phép đo RSSI giữa các board.
- **Đo thực tế dòng ngủ sâu (`≤ 5 µA`):** Cấp nguồn `3.8 V` vào pad `BAT+`/`BAT-` qua đồng hồ đo µA hoặc Nordic PPK2 (ngắt VBUS USB-C) sau khi chạy lệnh `qc sleep` để phát hiện board bị rò tụ/sót nhựa thông.
- **Kiểm tra tải sạc thật cho BQ25101:** Xác nhận chuyển dòng sạc `50 mA / 100 mA` trên `P0.13` và ngưỡng ngắt `4.2 V`.
- **Thermal & RF Burn-in (10–15 giây):** Chạy tải CPU 100% song song phát BLE `+8 dBm` để kiểm tra độ ổn định nhiệt và chống sụt áp (Brown-out).

---

## 8. Đóng góp & Bản quyền

Dự án chia sẻ mở cho cộng đồng Embedded & IoT tham khảo và tùy biến cho các quy trình kiểm định phần cứng trên nền tảng Nordic nRF52840 / Zephyr RTOS. Nếu bạn mở rộng thêm bài test I2C hoặc sơ đồ PCB Jig Pogo-pin, hãy tạo **Pull Request** để đóng góp cho cộng đồng.

Tài liệu chi tiết đi kèm:
- [docs/TEST_JIG_WIRING.md](docs/TEST_JIG_WIRING.md) — Sơ đồ đấu nối Jig Loopback, cầu chia áp SAADC & hướng dẫn đo dòng ngủ PPK2.
- [docs/DATASHEET_BENCHMARKS.md](docs/DATASHEET_BENCHMARKS.md) — Bảng ngưỡng datasheet & dấu hiệu nhận diện chip giả/lỗi hàn.
