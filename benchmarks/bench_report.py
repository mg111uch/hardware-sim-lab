#!/usr/bin/env python3
"""Unified XPU benchmark report (Phase 0 contract).

Reads JSON result files from benchmarks/results/*.json and prints a table with
simulated cycles (plus load/exec/compute/read breakdown), MACs, memory words,
VSE-calibrated estimated energy and wall-clock time reported separately.

Energy uses the VSE DEFAULT 7nm dynamic constants
(virtual_silicon/vse/silicon/process.py): mac_energy_pj * MACs +
sram_energy_pj_per_bit * memory_bits. Static/leakage/FPGA calibration is
Phase 5 (awaits measured FPGA resources).
"""
from __future__ import annotations

import argparse
import glob
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "virtual_silicon"))
try:
    from vse.silicon.process import DEFAULT as VSE_DEFAULT  # type: ignore
except Exception:  # pragma: no cover - fallback if VSE unavailable
    VSE_DEFAULT = None

COLS = ("XPU", "WORKLOAD", "OK", "CYCLES", "LOAD", "EXEC", "COMP", "READ",
        "MACS", "MAC/CYC", "MEM_W", "ENERGY_pJ", "E/MAC_pJ", "WALL_MS")


def _vse_energy(row: dict) -> float:
    macs = row.get("macs", 0) or 0
    mem_words = row.get("mem_accesses", 0) or 0
    if VSE_DEFAULT is not None:
        bits = mem_words * 16
        return macs * VSE_DEFAULT.mac_energy_pj + bits * VSE_DEFAULT.sram_energy_pj_per_bit
    return float(row.get("estimated_energy_pj", 0.0) or 0.0)


def _row_cells(r: dict) -> list[str]:
    cycles = r.get("simulated_cycles", "-")
    macs = r.get("macs", "-")
    return [
        str(r.get("xpu", "?")), str(r.get("workload", "?")),
        "OK" if r.get("ok") else "FAIL", str(cycles),
        str(r.get("load_cycles", "-")), str(r.get("exec_cycles", "-")),
        str(r.get("compute_cycles", "-")), str(r.get("read_cycles", "-")),
        str(macs), str(r.get("macs_per_cycle", "-")),
        str(r.get("mem_accesses", "-")),
        "%.1f" % _vse_energy(r),
        "%.3f" % (_vse_energy(r) / macs) if isinstance(macs, (int, float)) and macs else "-",
        str(r.get("wall_ms", "-")),
    ]


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--results", default=str(Path(__file__).resolve().parent / "results"))
    ap.add_argument("--json", action="store_true", help="emit combined JSON (for VSE calibration)")
    ap.add_argument("--markdown", action="store_true", help="emit Markdown table")
    args = ap.parse_args()
    rows = []
    for p in sorted(glob.glob(str(Path(args.results) / "*.json"))):
        try:
            rows.append(json.loads(Path(p).read_text(encoding="utf-8")))
        except Exception as exc:  # pragma: no cover
            print(f"# skipped {p}: {exc}")
    if args.json:
        print(json.dumps({"results": rows}, indent=2))
        return
    if args.markdown:
        print("| " + " | ".join(COLS) + " |")
        print("|" + "|".join(["---"] * len(COLS)) + "|")
        for r in rows:
            print("| " + " | ".join(_row_cells(r)) + " |")
        return
    widths = (14, 20, 5, 7, 5, 5, 5, 5, 7, 8, 6, 10, 9, 9)
    header = " ".join(c.ljust(w) if i < 2 else c.rjust(w)
                      for i, (c, w) in enumerate(zip(COLS, widths)))
    print(header)
    print("-" * len(header))
    for r in rows:
        cells = _row_cells(r)
        print(" ".join(c.ljust(w) if i < 2 else c.rjust(w)
                       for i, (c, w) in enumerate(zip(cells, widths))))
    print("# wall-clock is reported separately from simulated cycles (OHL rule).")
    print("# energy = VSE DEFAULT 7nm dynamic model (1.0 pJ/MAC + 0.005 pJ/SRAM-bit).")


if __name__ == "__main__":
    main()
