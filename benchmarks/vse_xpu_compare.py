#!/usr/bin/env python3
"""Full VSE energy/area comparison for all OHL XPU benchmark result rows.

Reads every benchmarks/results/*.json row (except this report itself), and
derives:
- Energy breakdown via VSE silicon `estimate_power` (DEFAULT 7 nm dynamic
  constants: 1.0 pJ/MAC + 0.005 pJ/SRAM-bit, plus optional static/thermal with
  a modeled 1 GHz clock for power only; wall-clock stays separate in the JSON).
- Area breakdown via VSE silicon `estimate_area` on a minimal chip proxy
  (MAC units + SRAM bytes + NoC nodes); programmable control logic is not
  modeled, so same-throughput NPU4/GPU4 rows tie on area by construction.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "virtual_silicon"))

from vse.silicon.area import estimate_area  # noqa: E402
from vse.silicon.power import estimate_power  # noqa: E402
from vse.silicon.process import DEFAULT as TECH  # noqa: E402

RESULTS = ROOT / "benchmarks" / "results"
OUT = RESULTS / "vse_xpu_compare.json"
CLOCK_HZ = 1e9  # modeled 1 GHz clock only for average/static power conversion

CHIPS = {
    "npu4": SimpleNamespace(num_pes=4, macs_per_pe=4, sram_bytes=16, noc_nodes=1),
    "npu4_rtl": SimpleNamespace(num_pes=4, macs_per_pe=4, sram_bytes=16, noc_nodes=1),
    "gpu4": SimpleNamespace(num_pes=4, macs_per_pe=4, sram_bytes=32, noc_nodes=1),
    "gpu8": SimpleNamespace(num_pes=8, macs_per_pe=4, sram_bytes=32, noc_nodes=1),
}


def _row(path: Path) -> dict:
    raw = json.loads(path.read_text(encoding="utf-8"))
    xpu = raw.get("xpu", "?")
    chip = CHIPS.get(xpu)
    cycles = int(raw.get("simulated_cycles", 0) or 0)
    macs = int(raw.get("macs", 0) or 0)
    mem_words = int(raw.get("mem_accesses", 0) or 0)
    memory_bytes = int(raw.get("memory_bytes", mem_words * 2) or 0)
    latency_s = (cycles if cycles > 0 else 1) / CLOCK_HZ
    result = SimpleNamespace(
        total_macs=macs,
        memory_traffic={"sram_read_bytes": memory_bytes, "sram_write_bytes": 0},
        noc={"bytes": 0},
        tokens=1,
        latency_seconds=latency_s,
        tokens_per_second=1.0 / latency_s,
    )
    p = estimate_power(result, tech=TECH, chip=chip)
    area = estimate_area(chip, TECH) if chip else None
    energy_pj = p.total_energy_uj * 1e6
    row = {
        "xpu": xpu,
        "workload": raw.get("workload"),
        "cycles": cycles,
        "macs": macs,
        "cycles_per_mac": round(cycles / macs, 4) if macs else None,
        "macs_per_cycle": round(macs / cycles, 3) if cycles else None,
        "memory_words": mem_words,
        "memory_bytes": memory_bytes,
        "energy_pj": round(energy_pj, 3),
        "energy_compute_pj": round(p.compute_energy_uj * 1e6, 3),
        "energy_memory_pj": round(p.memory_energy_uj * 1e6, 3),
        "energy_pj_per_mac": round(energy_pj / macs, 3) if macs else None,
        "reported_energy_pj": raw.get("estimated_energy_pj"),
        "area_mm2": round(area.total_area_mm2, 6) if area else None,
        "area_compute_mm2": round(area.compute_area_mm2, 6) if area else None,
        "area_sram_mm2": round(area.sram_area_mm2, 6) if area else None,
        "area_noc_mm2": round(area.noc_area_mm2, 6) if area else None,
        "power": {
            "average_watts": round(p.average_power_watts, 9),
            "static_watts": round(p.static_power_watts, 9),
            "thermal_density_w_per_mm2": round(p.thermal_density_w_per_mm2, 9),
            "thermally_feasible": p.thermally_feasible,
        },
        "chip": ({
            "num_pes": chip.num_pes, "macs_per_pe": chip.macs_per_pe,
            "sram_bytes": chip.sram_bytes, "noc_nodes": chip.noc_nodes,
        } if chip else None),
        "note": raw.get("note", ""),
    }
    return row


def main() -> int:
    rows = []
    for path in sorted(RESULTS.glob("*.json")):
        if path.name == OUT.name:
            continue
        try:
            rows.append(_row(path))
        except Exception as exc:  # pragma: no cover - malformed result file
            print(f"# skipped {path.name}: {exc}", file=sys.stderr)
    rows.sort(key=lambda r: (r["xpu"], str(r["workload"])))
    doc = {
        "schema": "ohl_vse_xpu_compare/2",
        "method": (
            "energy=VSE estimate_power DEFAULT 7nm dynamic "
            "(1.0 pJ/MAC + 0.005 pJ/SRAM-bit); area=VSE estimate_area "
            "minimal chip proxy (MAC units+SRAM+NoC)"
        ),
        "power_assumptions": {
            "clock_hz_modeled": CLOCK_HZ,
            "tokens": 1,
            "wall_clock_separate": True,
            "note": "average/static power and thermal density use a modeled "
                    "1 GHz clock; energy is clock-independent",
        },
        "area_caveat": (
            "programmable GPU control logic/area overhead is not modeled; "
            "NPU4 and GPU4 same-throughput rows tie on area; tsu rows have "
            "no VSE p-bit area proxy (energy is memory-only proxy)"
        ),
        "rows": rows,
    }
    OUT.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    print("| XPU | Workload | Cycles | MACs | MAC/cyc | E_pJ (comp+mem) | "
          "E/MAC | Area_mm2 (comp/sram/noc) |")
    print("|---|---|---:|---:|---:|---:|---:|---|")
    for r in rows:
        e = r["energy_pj"]
        em = r["energy_pj_per_mac"]
        area = (f"{r['area_mm2']} ({r['area_compute_mm2']}/"
                f"{r['area_sram_mm2']}/{r['area_noc_mm2']})"
                if r["area_mm2"] is not None else "-")
        print(f"| {r['xpu']} | {r['workload']} | {r['cycles']} | {r['macs']} | "
              f"{r['macs_per_cycle'] if r['macs_per_cycle'] is not None else '-'} | "
              f"{e:.1f} ({r['energy_compute_pj']:.1f}+{r['energy_memory_pj']:.1f}) | "
              f"{em if em is not None else '-'} | {area} |")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
