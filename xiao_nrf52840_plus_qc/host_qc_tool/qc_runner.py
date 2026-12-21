# Author: Beniot Phan (Phan Bao Tin)
"""Automated host QC runner for Seeed Studio XIAO nRF52840 Plus (SKU 102010672).

Supports:
  - Auto-UF2 bootloader detection and batch flashing over USB-C
  - USB CDC-ACM serial shell control and framed JSON parsing
  - Automated BLE RSSI sweep (0 / +4 / +8 dBm) via bleak
  - Configurable datasheet threshold evaluation & counterfeit red-flag checks
  - Rich terminal status dashboard and per-unit/batch report generation
"""

from __future__ import annotations

import argparse
import asyncio
import json
import os
import platform
import re
import shutil
import string
import sys
import time
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    serial = None  # type: ignore[assignment]

try:
    from bleak import BleakScanner
except ImportError:
    BleakScanner = None  # type: ignore[assignment]

try:
    from rich.console import Console
    from rich.panel import Panel
    from rich.table import Table
    from rich import box
except ImportError:
    Console = None  # type: ignore[assignment]

from report_generator import append_batch_csv, generate_markdown_report

JSON_START = "<<<QC_JSON_START>>>"
JSON_END = "<<<QC_JSON_END>>>"
ANSI_RE = re.compile(r"\x1B(?:[@-Z\\-_]|\[[0-?]*[ -/]*[@-~])")

XIAO_VIDS = {0x2886, 0x2FE3, 0x239A}  # Seeed, Zephyr USB, Adafruit UF2
UF2_VOLUME_LABELS = {"XIAO-SENSE", "XIAO-BLE", "NRF52BOOT"}


def strip_ansi(text: str) -> str:
    return ANSI_RE.sub("", text)


def load_thresholds(path: Path) -> Dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


def find_xiao_port(preferred: Optional[str] = None) -> Optional[str]:
    """Auto-detect Seeed XIAO nRF52840 Plus USB CDC-ACM serial port."""
    if preferred:
        return preferred
    if serial is None:
        return None
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        if p.vid in XIAO_VIDS:
            return p.device
    for p in ports:
        desc = (p.description or "").upper()
        if "XIAO" in desc or "NRF52" in desc or "ZEPHYR" in desc:
            return p.device
    return None


def find_uf2_drive() -> Optional[Path]:
    """Locate mounted factory UF2 bootloader volume on Windows/Linux/macOS."""
    sys_name = platform.system()
    if sys_name == "Windows":
        for letter in string.ascii_uppercase:
            root = Path(f"{letter}:\\")
            info_file = root / "INFO_UF2.TXT"
            if info_file.exists():
                try:
                    txt = info_file.read_text(encoding="utf-8", errors="ignore").upper()
                    if any(lbl in txt for lbl in ("NRF52840", "XIAO", "SEEED")):
                        return root
                except OSError:
                    continue
    elif sys_name == "Darwin":
        vols = Path("/Volumes")
        if vols.exists():
            for d in vols.iterdir():
                if d.name.upper() in UF2_VOLUME_LABELS or (d / "INFO_UF2.TXT").exists():
                    return d
    else:
        for base in (Path("/media"), Path("/run/media")):
            if not base.exists():
                continue
            for root_dir, dirs, files in os.walk(base):
                if "INFO_UF2.TXT" in files:
                    return Path(root_dir)
                if root_dir.count(os.sep) - str(base).count(os.sep) >= 2:
                    dirs[:] = []
    return None


def touch_1200_baud(port: str) -> None:
    """Trigger Adafruit/Seeed UF2 bootloader reset via 1200-baud DTR drop."""
    if serial is None:
        return
    try:
        with serial.Serial(port, baudrate=1200, timeout=0.5) as ser:
            ser.dtr = False
            time.sleep(0.15)
    except Exception:
        pass


def flash_uf2_firmware(uf2_path: Path, port_hint: Optional[str] = None,
                       timeout_s: float = 30.0) -> Optional[str]:
    """Flash zephyr.uf2 via factory USB-C UF2 bootloader and wait for CDC-ACM."""
    if not uf2_path.exists():
        raise FileNotFoundError(f"UF2 image not found: {uf2_path}")

    drive = find_uf2_drive()
    if drive is None and port_hint:
        touch_1200_baud(port_hint)
        deadline = time.time() + 10.0
        while time.time() < deadline:
            drive = find_uf2_drive()
            if drive is not None:
                break
            time.sleep(0.4)

    if drive is None:
        raise RuntimeError(
            "UF2 bootloader drive not found. Double-tap RESET on the XIAO "
            "nRF52840 Plus until the bootloader drive mounts and retry."
        )

    dst = drive / uf2_path.name
    shutil.copyfile(str(uf2_path), str(dst))
    # Give bootloader time to program flash and reboot into QC firmware
    time.sleep(2.0)

    deadline = time.time() + timeout_s
    while time.time() < deadline:
        found = find_xiao_port(port_hint if port_hint else None)
        if found is not None:
            time.sleep(0.8)
            return found
        time.sleep(0.5)
    return None


def send_qc_command(ser: Any, cmd: str, timeout_s: float = 30.0) -> Dict[str, Any]:
    """Send a Zephyr Shell `qc ...` command and parse framed JSON response."""
    ser.reset_input_buffer()
    ser.write(b"\r\n")
    time.sleep(0.1)
    ser.reset_input_buffer()
    ser.write((cmd.strip() + "\r\n").encode("utf-8"))
    ser.flush()

    deadline = time.time() + timeout_s
    buf = ""
    capturing = False
    json_lines: List[str] = []

    while time.time() < deadline:
        chunk = ser.read(ser.in_waiting or 1)
        if not chunk:
            continue
        buf += chunk.decode("utf-8", errors="ignore")
        while "\n" in buf:
            raw_line, buf = buf.split("\n", 1)
            line = strip_ansi(raw_line).strip()
            if JSON_START in line:
                capturing = True
                json_lines = []
                continue
            if JSON_END in line and capturing:
                payload = "".join(json_lines).strip()
                if not payload:
                    raise RuntimeError(f"Empty JSON frame returned for '{cmd}'")
                return json.loads(payload)
            if capturing and line:
                json_lines.append(line)

    raise TimeoutError(f"Timed out after {timeout_s:.0f}s waiting for JSON from '{cmd}'")


async def _scan_ble_level(device_id: str, duration_s: float) -> List[int]:
    """Scan BLE advertisements matching XQC+DEVICEID or XIAO_QC_<LAST4>."""
    if BleakScanner is None:
        return []
    dev_id_bytes = bytes.fromhex(device_id) if len(device_id) == 16 else b""
    last4 = device_id[-4:].upper() if len(device_id) >= 4 else ""
    expected_name = f"XIAO_QC_{last4}"
    samples: List[int] = []

    def _cb(device: Any, adv: Any) -> None:
        matched = False
        mfg = getattr(adv, "manufacturer_data", {}) or {}
        if 0xFFFF in mfg:
            raw = bytes(mfg[0xFFFF])
            if len(raw) >= 11 and raw[:3] == b"XQC":
                if not dev_id_bytes or raw[3:11] == dev_id_bytes:
                    matched = True
        name = (getattr(adv, "local_name", None) or getattr(device, "name", "") or "").upper()
        if not matched and last4 and name == expected_name:
            matched = True
        if matched and getattr(adv, "rssi", None) is not None:
            samples.append(int(adv.rssi))

    scanner = BleakScanner(detection_callback=_cb)
    await scanner.start()
    try:
        await asyncio.sleep(duration_s)
    finally:
        await scanner.stop()
    return samples


def run_ble_rssi_sweep(ser: Any, device_id: str,
                       thresholds: Dict[str, Any]) -> Dict[str, Any]:
    """Sweep DUT BLE TX power 0 / +4 / +8 dBm and measure host RSSI."""
    cfg = thresholds.get("tier7_rf_ble", {}).get("ble_rssi_sweep", {})
    scan_s = float(cfg.get("scan_duration_s", 3.0))
    min_map = {
        "0": float(cfg.get("min_rssi_0dbm", -88.0)),
        "4": float(cfg.get("min_rssi_4dbm", -84.0)),
        "8": float(cfg.get("min_rssi_8dbm", -80.0)),
    }
    min_delta = float(cfg.get("min_delta_0_to_8_db", 2.0))

    result: Dict[str, Any] = {"levels": {}, "status": "PASS", "delta_0_to_8_db": None}
    if BleakScanner is None:
        result["status"] = "SKIP"
        result["reason"] = "bleak not installed"
        return result

    for lvl in ("0", "4", "8"):
        try:
            resp = send_qc_command(ser, f"qc ble_tx {lvl}", timeout_s=10.0)
            if resp.get("state") != "ON":
                result["levels"][lvl] = {"samples": 0, "avg_rssi": None, "status": "FAIL"}
                result["status"] = "FAIL"
                continue
            time.sleep(0.2)
            samples = asyncio.run(_scan_ble_level(device_id, scan_s))
            if samples:
                avg_r = sum(samples) / len(samples)
                st = "PASS" if avg_r >= min_map[lvl] else "FAIL"
                result["levels"][lvl] = {
                    "samples": len(samples),
                    "avg_rssi": avg_r,
                    "min_rssi": min(samples),
                    "max_rssi": max(samples),
                    "status": st,
                }
                if st == "FAIL":
                    result["status"] = "FAIL"
            else:
                result["levels"][lvl] = {
                    "samples": 0,
                    "avg_rssi": None,
                    "min_rssi": None,
                    "max_rssi": None,
                    "status": "FAIL",
                }
                result["status"] = "FAIL"
        except Exception as exc:
            result["levels"][lvl] = {"samples": 0, "avg_rssi": None, "status": "FAIL", "error": str(exc)}
            result["status"] = "FAIL"

    try:
        send_qc_command(ser, "qc ble_tx off", timeout_s=5.0)
    except Exception:
        pass

    r0 = result["levels"].get("0", {}).get("avg_rssi")
    r8 = result["levels"].get("8", {}).get("avg_rssi")
    if r0 is not None and r8 is not None:
        delta = r8 - r0
        result["delta_0_to_8_db"] = delta
        if delta < min_delta:
            result["status"] = "WARN" if result["status"] == "PASS" else result["status"]

    return result


def evaluate_report(report_data: Dict[str, Any], thresholds: Dict[str, Any],
                    ble_sweep: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    """Evaluate all 8 firmware tiers + red flags against thresholds.json."""
    tiers = {int(t["tier"]): t for t in report_data.get("tiers", []) if "tier" in t}
    jig_mode = bool(report_data.get("jig_mode", False))
    tier_evals: Dict[int, Dict[str, Any]] = {}
    all_findings: List[str] = []
    red_flags: List[Dict[str, Any]] = []
    overall = "PASS"

    def escalate(cur: str, nxt: str) -> str:
        if nxt == "FAIL":
            return "FAIL"
        if nxt == "WARN" and cur != "FAIL":
            return "WARN"
        return cur

    def add_flag(label: str, ok: bool, detail: str, severity: str = "FAIL") -> None:
        red_flags.append({"label": label, "ok": ok, "detail": detail, "severity": severity})

    # --- Tier 1: Silicon Authenticity ---
    t1 = tiers.get(1)
    th1 = thresholds.get("tier1_silicon", {})
    if t1:
        m = t1.get("metrics", {})
        st = t1.get("status", "FAIL")
        fnd: List[str] = []
        part_ok = str(m.get("ficr_part", "")).upper() == str(th1.get("expected_part", "0x00052840")).upper()
        pkg_ok = str(m.get("ficr_package", "")).upper() == str(th1.get("expected_package", "0x00002004")).upper()
        geom_ok = (m.get("ficr_ram_kb") == th1.get("expected_ram_kb", 256)
                   and m.get("ficr_flash_kb") == th1.get("expected_flash_kb", 1024))
        pt_ok = bool(m.get("prodtest_done", False))
        eng = bool(m.get("eng_sample_flag", False))

        add_flag("FICR PART = nRF52840", part_ok, str(m.get("ficr_part", "N/A")))
        add_flag("FICR PACKAGE = QI73 (0x2004)", pkg_ok, f"{m.get('ficr_package', 'N/A')} ({m.get('package_name', '')})")
        add_flag("Memory = 256KB RAM / 1MB Flash", geom_ok, f"{m.get('ficr_ram_kb')}KB / {m.get('ficr_flash_kb')}KB")
        add_flag("FICR PRODTEST Completed", pt_ok, f"{m.get('prodtest_0')} / {m.get('prodtest_1')} / {m.get('prodtest_2')}")
        add_flag("Not Engineering Sample", not eng, f"Variant={m.get('ficr_variant')}", severity="WARN")

        if not (part_ok and pkg_ok and geom_ok and (pt_ok or not th1.get("require_prodtest_done", True))):
            st = escalate(st, "FAIL")
            fnd.append("T1 silicon authenticity check failed")
        elif eng and th1.get("warn_on_eng_sample", True):
            st = escalate(st, "WARN")
            fnd.append("T1 engineering sample silicon")
        tier_evals[1] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # --- Tier 2: Clocks ---
    t2 = tiers.get(2)
    th2 = thresholds.get("tier2_clocks", {})
    if t2:
        m = t2.get("metrics", {})
        st = t2.get("status", "FAIL")
        fnd = []
        drift = abs(float(m.get("cross_clock_drift_ppm", 9999.0)))
        if th2.get("require_lfxo_running", True) and not m.get("lfxo_running", False):
            st = escalate(st, "FAIL")
            fnd.append("LFXO 32.768 kHz crystal not running")
        if drift > float(th2.get("max_abs_drift_ppm", 100.0)):
            st = escalate(st, "FAIL")
            fnd.append(f"Clock drift {drift:.1f} ppm > limit")
        elif drift > float(th2.get("warn_abs_drift_ppm", 50.0)):
            st = escalate(st, "WARN")
            fnd.append(f"Clock drift {drift:.1f} ppm > warn")
        tier_evals[2] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # --- Tier 3: Compute ---
    t3 = tiers.get(3)
    th3 = thresholds.get("tier3_compute", {})
    if t3:
        m = t3.get("metrics", {})
        st = t3.get("status", "FAIL")
        fnd = []
        mhz = float(m.get("cpu_mhz", 0.0))
        if not (th3.get("cpu_mhz_min", 63.5) <= mhz <= th3.get("cpu_mhz_max", 64.5)):
            st = escalate(st, "FAIL")
            fnd.append(f"CPU MHz {mhz:.3f} out of range")
        if int(m.get("ram_errors", 1)) > int(th3.get("max_ram_errors", 0)):
            st = escalate(st, "FAIL")
            fnd.append(f"RAM March-C- errors={m.get('ram_errors')}")
        if not m.get("flash_rw_ok", False):
            st = escalate(st, "FAIL")
            fnd.append("Internal flash R/W failed")
        tier_evals[3] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # --- Tier 4: Security ---
    t4 = tiers.get(4)
    th4 = thresholds.get("tier4_security", {})
    if t4:
        m = t4.get("metrics", {})
        st = t4.get("status", "FAIL")
        fnd = []
        ent = float(m.get("trng_shannon_entropy", 0.0))
        pv = float(m.get("trng_monobit_p_value", 0.0))
        rep = int(m.get("trng_repeat_blocks", 99))
        sec_ok = bool(m.get("aes_ccm_kat_ok")) and bool(m.get("sha256_kat_ok"))
        add_flag("CryptoCell AES-CCM & SHA-256 KAT", sec_ok, "RFC 3610 + FIPS 180-4")
        add_flag(
            "HW TRNG Entropy >= 7.50",
            ent >= float(th4.get("min_trng_shannon_entropy", 7.50)) and pv >= float(th4.get("min_trng_monobit_p", 0.001)),
            f"H={ent:.3f}, p={pv:.4f}",
        )
        if not sec_ok:
            st = escalate(st, "FAIL")
            fnd.append("Crypto KAT failed")
        if ent < float(th4.get("min_trng_shannon_entropy", 7.50)) or pv < float(th4.get("min_trng_monobit_p", 0.001)) or rep > int(th4.get("max_trng_repeat_blocks", 0)):
            st = escalate(st, "FAIL")
            fnd.append("TRNG statistical test failed")
        tier_evals[4] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # --- Tier 5: QSPI ---
    t5 = tiers.get(5)
    th5 = thresholds.get("tier5_qspi", {})
    if t5:
        m = t5.get("metrics", {})
        st = t5.get("status", "FAIL")
        fnd = []
        jedec = str(m.get("jedec_id", "")).upper()
        jedec_ok = jedec == str(th5.get("expected_jedec_id", "85 60 15")).upper()
        size_ok = int(m.get("flash_size_bytes", 0)) == int(th5.get("expected_size_bytes", 2097152))
        add_flag("QSPI P25Q16H JEDEC (85 60 15)", jedec_ok and size_ok, f"JEDEC={jedec}, size={m.get('flash_size_bytes')}B")
        if not jedec_ok or not size_ok:
            st = escalate(st, "FAIL")
            fnd.append(f"QSPI JEDEC/size mismatch ({jedec})")
        if float(m.get("read_mbps", 0.0)) < float(th5.get("min_read_mbps", 2.0)):
            st = escalate(st, "WARN")
            fnd.append(f"QSPI read speed low ({m.get('read_mbps')} MB/s)")
        tier_evals[5] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # --- Tier 6: IO Matrix ---
    t6 = tiers.get(6)
    th6 = thresholds.get("tier6_io_matrix", {})
    if t6:
        m = t6.get("metrics", {})
        st = t6.get("status", "FAIL")
        fnd = []
        if int(m.get("gpio_stuck_count", 0)) > 0 or int(m.get("gpio_short_count", 0)) > 0:
            st = escalate(st, "FAIL")
            fnd.append(f"GPIO fault: {m.get('gpio_first_fault')}")
        if jig_mode and not m.get("saadc_ladder_ok", False):
            st = escalate(st, "FAIL")
            fnd.append("SAADC resistor ladder out of +/-10% window")
        tier_evals[6] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # --- Tier 7: RF / BLE ---
    t7 = tiers.get(7)
    if t7:
        m = t7.get("metrics", {})
        st = t7.get("status", "FAIL")
        fnd = []
        if not (m.get("phy_2m_supported") and m.get("phy_coded_supported") and m.get("ext_adv_supported")):
            st = escalate(st, "FAIL")
            fnd.append("Missing BLE 5.x 2M/Coded/ExtAdv hardware support")
        if ble_sweep and ble_sweep.get("status") in ("FAIL", "WARN"):
            st = escalate(st, ble_sweep["status"])
            fnd.append(f"Host BLE RSSI sweep {ble_sweep['status']}")
        tier_evals[7] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # --- Tier 8: Power ---
    t8 = tiers.get(8)
    th8 = thresholds.get("tier8_power", {})
    if t8:
        m = t8.get("metrics", {})
        st = t8.get("status", "FAIL")
        fnd = []
        if th8.get("require_dcdc_reg1", True) and not m.get("dcdc_reg1_enabled", False):
            st = escalate(st, "FAIL")
            fnd.append("REG1 DC-DC not enabled")
        if not m.get("vbat_adc_ok", False):
            st = escalate(st, "FAIL")
            fnd.append("VBAT ADC measurement failed")
        tier_evals[8] = {"status": st, "findings": fnd}
        overall = escalate(overall, st)
        all_findings.extend(fnd)

    # Ensure all 8 tiers were present
    if len(tiers) < 8:
        overall = "FAIL"
        all_findings.append(f"Incomplete report ({len(tiers)}/8 tiers present)")

    return {
        "overall_verdict": overall,
        "tier_evals": tier_evals,
        "red_flags": red_flags,
        "all_findings": all_findings,
    }


def render_dashboard(report_data: Dict[str, Any], eval_result: Dict[str, Any],
                     ble_sweep: Optional[Dict[str, Any]] = None) -> None:
    """Render rich color terminal dashboard (falls back cleanly to plain text)."""
    tiers = report_data.get("tiers", [])
    tier_evals = eval_result.get("tier_evals", {})
    verdict = eval_result.get("overall_verdict", "FAIL")

    if Console is None:
        print(f"=== XIAO nRF52840 Plus QC Report: {report_data.get('device_id')} | VERDICT: {verdict} ===")
        for t in tiers:
            tn = int(t.get("tier", 0))
            st = tier_evals.get(tn, {}).get("status", t.get("status", "FAIL"))
            print(f"  Tier {tn}: {t.get('name', ''):<34s} [{st}]  {t.get('summary', '')}")
        return

    console = Console()
    t1_m = next((t.get("metrics", {}) for t in tiers if t.get("tier") == 1), {})
    info_txt = (
        f"[bold]DEVICEID:[/bold] {report_data.get('device_id', 'UNKNOWN')}   "
        f"[bold]BLE ADDR:[/bold] {t1_m.get('ble_addr', 'N/A')}   "
        f"[bold]VARIANT:[/bold] {t1_m.get('ficr_variant', 'N/A')}   "
        f"[bold]JIG:[/bold] {report_data.get('jig_mode', False)}"
    )
    console.print(Panel(info_txt, title="XIAO nRF52840 Plus (SKU 102010672) — Authenticity & QC Suite", border_style="cyan"))

    table = Table(box=box.ROUNDED, show_header=True, header_style="bold white")
    table.add_column("Tier", justify="center", width=6)
    table.add_column("Validation Module", width=34)
    table.add_column("Status", justify="center", width=8)
    table.add_column("Time (ms)", justify="right", width=10)
    table.add_column("Summary")

    color_map = {"PASS": "bold green", "WARN": "bold yellow", "FAIL": "bold red", "SKIP": "dim"}
    for t in tiers:
        tn = int(t.get("tier", 0))
        st = tier_evals.get(tn, {}).get("status", t.get("status", "FAIL"))
        table.add_row(
            str(tn),
            str(t.get("name", "")),
            f"[{color_map.get(st, 'white')}]{st}[/]",
            str(t.get("duration_ms", 0)),
            str(t.get("summary", "")),
        )
    console.print(table)

    if ble_sweep and ble_sweep.get("levels"):
        rf_tbl = Table(title="Host BLE RSSI Sweep", box=box.SIMPLE)
        rf_tbl.add_column("TX Power", justify="center")
        rf_tbl.add_column("Samples", justify="right")
        rf_tbl.add_column("Avg RSSI (dBm)", justify="right")
        rf_tbl.add_column("Range (dBm)", justify="center")
        rf_tbl.add_column("Status", justify="center")
        for lvl in ("0", "4", "8"):
            e = ble_sweep["levels"].get(lvl, {})
            avg_s = f"{e['avg_rssi']:.1f}" if e.get("avg_rssi") is not None else "N/A"
            rng_s = f"{e['min_rssi']}..{e['max_rssi']}" if e.get("min_rssi") is not None else "N/A"
            st = e.get("status", "SKIP")
            rf_tbl.add_row(f"+{lvl} dBm", str(e.get("samples", 0)), avg_s, rng_s,
                           f"[{color_map.get(st, 'white')}]{st}[/]")
        console.print(rf_tbl)

    v_style = "green" if verdict == "PASS" else ("yellow" if verdict == "WARN" else "red")
    console.print(Panel(f"[{color_map.get(verdict, 'white')}]OVERALL QC VERDICT: {verdict}[/]", border_style=v_style))


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Automated QC Validation Runner for Seeed Studio XIAO nRF52840 Plus"
    )
    parser.add_argument("--port", default=None, help="Serial port (auto-detected if omitted)")
    parser.add_argument("--baud", type=int, default=115200, help="Serial baud rate (default: 115200)")
    parser.add_argument("--uf2", type=Path, default=None, help="Optional zephyr.uf2 to flash before testing")
    parser.add_argument("--jig", action="store_true", help="Enable strict jig loopback & SAADC ladder verification")
    parser.add_argument("--skip-ble", action="store_true", help="Skip host BLE RSSI sweep")
    parser.add_argument("--enter-sleep", action="store_true", help="Send `qc sleep` at end for PPK2 current test")
    parser.add_argument(
        "--thresholds",
        type=Path,
        default=Path(__file__).resolve().parent / "thresholds.json",
        help="Path to thresholds.json",
    )
    parser.add_argument("--output-dir", type=Path, default=Path("qc_reports"), help="Directory for MD/CSV reports")
    parser.add_argument("--batch-id", default="BATCH-001", help="Batch identifier for CSV traceability")
    parser.add_argument("--operator", default="QC-AUTO", help="Operator name/ID for traceability")
    parser.add_argument("--dry-run-json", type=Path, default=None, help="Evaluate an existing firmware JSON file without hardware")
    return parser.parse_args(argv)


def main(argv: Optional[List[str]] = None) -> int:
    args = parse_args(argv)
    thresholds = load_thresholds(args.thresholds)
    ble_sweep: Optional[Dict[str, Any]] = None

    if args.dry_run_json is not None:
        report_data = json.loads(args.dry_run_json.read_text(encoding="utf-8"))
    else:
        if serial is None:
            print("ERROR: pyserial is required. Install via: pip install -r requirements.txt", file=sys.stderr)
            return 2

        port = args.port
        if args.uf2 is not None:
            print(f"[QC] Flashing {args.uf2} via UF2 bootloader...")
            port = flash_uf2_firmware(args.uf2, port_hint=port)
            if port is None:
                print("ERROR: Could not re-detect XIAO serial port after UF2 flash.", file=sys.stderr)
                return 2
        else:
            port = find_xiao_port(port)

        if port is None:
            print("ERROR: No XIAO nRF52840 Plus serial port detected. Specify --port.", file=sys.stderr)
            return 2

        print(f"[QC] Connecting to {port} @ {args.baud} baud...")
        with serial.Serial(port, baudrate=args.baud, timeout=0.25) as ser:
            cmd = "qc run --jig" if args.jig else "qc run --nojig"
            print(f"[QC] Executing `{cmd}` (Tiers 1-8)...")
            report_data = send_qc_command(ser, cmd, timeout_s=45.0)
            device_id = str(report_data.get("device_id", "UNKNOWN"))

            if not args.skip_ble:
                print("[QC] Running host BLE RSSI sweep (0 / +4 / +8 dBm)...")
                ble_sweep = run_ble_rssi_sweep(ser, device_id, thresholds)

            if args.enter_sleep:
                print("[QC] Commanding DUT into System OFF deep sleep (`qc sleep`)...")
                try:
                    send_qc_command(ser, "qc sleep", timeout_s=5.0)
                except Exception:
                    pass

    eval_result = evaluate_report(report_data, thresholds, ble_sweep=ble_sweep)
    render_dashboard(report_data, eval_result, ble_sweep=ble_sweep)

    md_path = generate_markdown_report(
        report_data,
        eval_result,
        args.output_dir,
        batch_id=args.batch_id,
        operator=args.operator,
        ble_sweep=ble_sweep,
    )
    csv_path = append_batch_csv(
        report_data,
        eval_result,
        args.output_dir,
        batch_id=args.batch_id,
        operator=args.operator,
        ble_sweep=ble_sweep,
    )
    print(f"[QC] Report saved: {md_path}")
    print(f"[QC] Batch CSV updated: {csv_path}")

    return 0 if eval_result["overall_verdict"] in ("PASS", "WARN") else 1


if __name__ == "__main__":
    raise SystemExit(main())
