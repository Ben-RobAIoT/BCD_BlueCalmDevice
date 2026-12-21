# Author: Beniot Phan (Phan Bao Tin)
"""Traceable per-unit Markdown and batch CSV QC report generator."""

from __future__ import annotations

import csv
import datetime as dt
import json
from pathlib import Path
from typing import Any, Dict, List


CSV_HEADERS: List[str] = [
    "timestamp_utc",
    "batch_id",
    "operator",
    "device_id",
    "ble_addr",
    "variant",
    "package",
    "jig_mode",
    "overall_verdict",
    "t1_silicon",
    "t2_clocks",
    "drift_ppm",
    "t3_compute",
    "cpu_mhz",
    "ram_errors",
    "temp_idle_c",
    "temp_delta_c",
    "t4_security",
    "trng_entropy",
    "trng_monobit_p",
    "t5_qspi",
    "qspi_jedec",
    "qspi_read_mbps",
    "t6_io_matrix",
    "gpio_stuck",
    "gpio_shorts",
    "t7_rf_ble",
    "ble_rssi_0dbm",
    "ble_rssi_4dbm",
    "ble_rssi_8dbm",
    "t8_power",
    "vbat_mv",
    "dcdc_reg1",
    "total_duration_ms",
    "notes",
]


def _get_tier_map(report_data: Dict[str, Any]) -> Dict[int, Dict[str, Any]]:
    tiers = report_data.get("tiers", [])
    return {int(t.get("tier", 0)): t for t in tiers}


def _metric(tier: Dict[str, Any], key: str, default: Any = "") -> Any:
    return tier.get("metrics", {}).get(key, default)


def _format_val(val: Any) -> str:
    if isinstance(val, bool):
        return "true" if val else "false"
    if isinstance(val, float):
        return f"{val:.4f}".rstrip("0").rstrip(".")
    return str(val)


def generate_markdown_report(
    report_data: Dict[str, Any],
    eval_result: Dict[str, Any],
    output_dir: Path,
    batch_id: str = "UNASSIGNED",
    operator: str = "QC-AUTO",
    ble_sweep: Dict[str, Any] | None = None,
) -> Path:
    """Write a complete per-unit QC_Report_<DEVICEID>.md file."""
    output_dir.mkdir(parents=True, exist_ok=True)
    device_id = str(report_data.get("device_id", "UNKNOWN")).upper()
    ts_utc = dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    tier_map = _get_tier_map(report_data)
    t1 = tier_map.get(1, {})
    t5 = tier_map.get(5, {})
    t8 = tier_map.get(8, {})

    verdict = eval_result.get("overall_verdict", "FAIL")
    badge = {
        "PASS": "PASS ✅",
        "WARN": "WARN ⚠️",
        "FAIL": "FAIL ❌",
    }.get(verdict, verdict)

    lines: List[str] = [
        f"# QC Validation Report — XIAO nRF52840 Plus (`{device_id}`)",
        "",
        "## Unit Identity & Traceability",
        "",
        "| Field | Value |",
        "| :--- | :--- |",
        f"| **Timestamp (UTC)** | `{ts_utc}` |",
        f"| **Overall Verdict** | **{badge}** |",
        f"| **Batch ID** | `{batch_id}` |",
        f"| **Operator** | `{operator}` |",
        f"| **Board / SKU** | `{report_data.get('board', 'xiao_ble/nrf52840')}` / `{report_data.get('sku', '102010672')}` |",
        f"| **QC Suite Version** | `{report_data.get('suite_version', '1.0.0')}` |",
        f"| **FICR DEVICEID** | `{device_id}` |",
        f"| **BLE Address** | `{_metric(t1, 'ble_addr', 'N/A')}` ({_metric(t1, 'ble_addr_type', 'N/A')}) |",
        f"| **Silicon Variant / Pkg** | `{_metric(t1, 'ficr_variant', 'N/A')}` / `{_metric(t1, 'package_name', 'N/A')}` |",
        f"| **QSPI JEDEC ID** | `{_metric(t5, 'jedec_id', 'N/A')}` |",
        f"| **Jig Loopback Mode** | `{report_data.get('jig_mode', False)}` |",
        f"| **Total Duration** | `{report_data.get('total_duration_ms', 0)} ms` |",
        "",
        "## Authenticity & Red-Flag Checklist",
        "",
        "| Check | Result |",
        "| :--- | :--- |",
    ]

    for check in eval_result.get("red_flags", []):
        status_txt = "PASS" if check["ok"] else f"FLAG ({check['severity']})"
        lines.append(f"| {check['label']} | **{status_txt}** — {check['detail']} |")

    lines.extend([
        "",
        "## Tier Summary (Tiers 1–8)",
        "",
        "| Tier | Module | FW Status | Host Eval | Duration (ms) | Summary |",
        "| :---: | :--- | :---: | :---: | :---: | :--- |",
    ])

    tier_evals = eval_result.get("tier_evals", {})
    for t_num in range(1, 9):
        t = tier_map.get(t_num)
        if not t:
            lines.append(f"| {t_num} | Missing | FAIL | FAIL | 0 | Tier result absent |")
            continue
        he = tier_evals.get(t_num, {}).get("status", t.get("status", "FAIL"))
        lines.append(
            f"| {t_num} | {t.get('name', '')} | `{t.get('status', 'FAIL')}` | "
            f"**`{he}`** | {t.get('duration_ms', 0)} | {t.get('summary', '')} |"
        )

    lines.extend(["", "## Detailed Metrics per Tier", ""])
    for t_num in range(1, 9):
        t = tier_map.get(t_num)
        if not t:
            continue
        lines.extend([
            f"### Tier {t_num}: {t.get('name', '')}",
            "",
            "| Metric | Value |",
            "| :--- | :--- |",
        ])
        for k, v in t.get("metrics", {}).items():
            lines.append(f"| `{k}` | `{_format_val(v)}` |")
        findings = tier_evals.get(t_num, {}).get("findings", [])
        if findings:
            lines.append("")
            lines.append("**Threshold Findings:**")
            for f_item in findings:
                lines.append(f"- {f_item}")
        lines.append("")

    if ble_sweep:
        lines.extend([
            "## Host BLE RSSI Sweep (0 / +4 / +8 dBm)",
            "",
            "| Target TX Power | Samples | Avg RSSI (dBm) | Min RSSI (dBm) | Max RSSI (dBm) | Status |",
            "| :---: | :---: | :---: | :---: | :---: | :---: |",
        ])
        for lvl in ("0", "4", "8"):
            entry = ble_sweep.get("levels", {}).get(lvl, {})
            if not entry:
                continue
            avg_s = f"{entry['avg_rssi']:.1f}" if entry.get("avg_rssi") is not None else "N/A"
            min_s = f"{entry['min_rssi']:.1f}" if entry.get("min_rssi") is not None else "N/A"
            max_s = f"{entry['max_rssi']:.1f}" if entry.get("max_rssi") is not None else "N/A"
            lines.append(
                f"| `+{lvl} dBm` | {entry.get('samples', 0)} | {avg_s} | {min_s} | {max_s} | `{entry.get('status', 'SKIP')}` |"
            )
        delta = ble_sweep.get("delta_0_to_8_db")
        if delta is not None:
            lines.append(f"\n- **Measured RSSI Delta (0 → +8 dBm):** `{delta:+.1f} dB`")
        lines.append("")

    lines.extend([
        "## Power & Deep Sleep Verification Note",
        "",
        f"- **REG1 DC-DC Enabled:** `{_metric(t8, 'dcdc_reg1_enabled', 'N/A')}`",
        f"- **Measured VBAT:** `{_metric(t8, 'vbat_mv', 'N/A')} mV` (BQ25101 charging: `{_metric(t8, 'bq25101_charging', 'N/A')}`)",
        f"- **QSPI DPD Ready:** `{_metric(t8, 'qspi_dpd_ready', 'N/A')}` | **Wake Pin:** `{_metric(t8, 'wake_pin', 'D0 (P0.02 LOW)')}`",
        "- **System OFF Current Target:** `<= 5.0 uA` (verify externally with Nordic PPK2 after `qc sleep`)",
        "",
        "## Raw Firmware JSON Payload",
        "",
        "```json",
        json.dumps(report_data, indent=2),
        "```",
        "",
    ])

    report_path = output_dir / f"QC_Report_{device_id}.md"
    report_path.write_text("\n".join(lines), encoding="utf-8")
    return report_path


def append_batch_csv(
    report_data: Dict[str, Any],
    eval_result: Dict[str, Any],
    output_dir: Path,
    batch_id: str = "UNASSIGNED",
    operator: str = "QC-AUTO",
    ble_sweep: Dict[str, Any] | None = None,
) -> Path:
    """Append a single traceable row to batch_qc_summary.csv."""
    output_dir.mkdir(parents=True, exist_ok=True)
    csv_path = output_dir / "batch_qc_summary.csv"
    write_header = not csv_path.exists() or csv_path.stat().st_size == 0

    tier_map = _get_tier_map(report_data)
    tier_evals = eval_result.get("tier_evals", {})
    ts_utc = dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")

    def t_stat(num: int) -> str:
        return tier_evals.get(num, {}).get("status", tier_map.get(num, {}).get("status", "FAIL"))

    t1 = tier_map.get(1, {})
    t2 = tier_map.get(2, {})
    t3 = tier_map.get(3, {})
    t4 = tier_map.get(4, {})
    t5 = tier_map.get(5, {})
    t6 = tier_map.get(6, {})
    t8 = tier_map.get(8, {})

    levels = (ble_sweep or {}).get("levels", {})
    rssi_0 = levels.get("0", {}).get("avg_rssi", "")
    rssi_4 = levels.get("4", {}).get("avg_rssi", "")
    rssi_8 = levels.get("8", {}).get("avg_rssi", "")

    notes_list = eval_result.get("all_findings", [])
    notes = "; ".join(notes_list[:6])

    row: Dict[str, Any] = {
        "timestamp_utc": ts_utc,
        "batch_id": batch_id,
        "operator": operator,
        "device_id": str(report_data.get("device_id", "UNKNOWN")).upper(),
        "ble_addr": _metric(t1, "ble_addr", ""),
        "variant": _metric(t1, "ficr_variant", ""),
        "package": _metric(t1, "package_name", ""),
        "jig_mode": report_data.get("jig_mode", False),
        "overall_verdict": eval_result.get("overall_verdict", "FAIL"),
        "t1_silicon": t_stat(1),
        "t2_clocks": t_stat(2),
        "drift_ppm": _metric(t2, "cross_clock_drift_ppm", ""),
        "t3_compute": t_stat(3),
        "cpu_mhz": _metric(t3, "cpu_mhz", ""),
        "ram_errors": _metric(t3, "ram_errors", ""),
        "temp_idle_c": _metric(t3, "temp_idle_c", ""),
        "temp_delta_c": _metric(t3, "temp_delta_c", ""),
        "t4_security": t_stat(4),
        "trng_entropy": _metric(t4, "trng_shannon_entropy", ""),
        "trng_monobit_p": _metric(t4, "trng_monobit_p_value", ""),
        "t5_qspi": t_stat(5),
        "qspi_jedec": _metric(t5, "jedec_id", ""),
        "qspi_read_mbps": _metric(t5, "read_mbps", ""),
        "t6_io_matrix": t_stat(6),
        "gpio_stuck": _metric(t6, "gpio_stuck_count", ""),
        "gpio_shorts": _metric(t6, "gpio_short_count", ""),
        "t7_rf_ble": t_stat(7),
        "ble_rssi_0dbm": f"{rssi_0:.1f}" if isinstance(rssi_0, (int, float)) else "",
        "ble_rssi_4dbm": f"{rssi_4:.1f}" if isinstance(rssi_4, (int, float)) else "",
        "ble_rssi_8dbm": f"{rssi_8:.1f}" if isinstance(rssi_8, (int, float)) else "",
        "t8_power": t_stat(8),
        "vbat_mv": _metric(t8, "vbat_mv", ""),
        "dcdc_reg1": _metric(t8, "dcdc_reg1_enabled", ""),
        "total_duration_ms": report_data.get("total_duration_ms", 0),
        "notes": notes,
    }

    with csv_path.open("a", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=CSV_HEADERS)
        if write_header:
            writer.writeheader()
        writer.writerow(row)

    return csv_path
