#!/usr/bin/env python3
"""Formal OHL gate-level -> VSE calibration report.

Consumes build/netlist/crosscheck.json (OHL netlist runs vs VSE FPGA models),
computes parity checks + cycle calibration factors, and writes:
  - build/netlist/vse_calibration.json  (machine-readable calibration artifact)
  - docs/hardware_lab/VSE_CALIBRATION_REPORT.md (human report)

Run directly, via `make vse-calibrate`, or with --refresh to rerun crosscheck.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "virtual_silicon"))

from vse.fpga.spec import FPGASpec  # noqa: E402
from vse.silicon.process import DEFAULT as VSE_PROCESS  # noqa: E402

CROSSCHECK = ROOT / "build" / "netlist" / "crosscheck.json"
OUT_JSON = ROOT / "build" / "netlist" / "vse_calibration.json"
OUT_REPORT = ROOT / "docs" / "hardware_lab" / "VSE_CALIBRATION_REPORT.md"


def _rel_err(measured: float, predicted: float) -> float:
    return abs(measured - predicted) / max(1.0, abs(predicted))


def _check(name: str, measured, predicted, passed: bool, note: str = "") -> dict:
    if isinstance(measured, (int, float)) and isinstance(predicted, (int, float)):
        err = round(_rel_err(measured, predicted), 6)
    else:
        err = None
    return {
        "name": name, "measured_ohl": measured, "vse_predicted": predicted,
        "relative_error": err, "passed": bool(passed),
        "note": note,
    }


def build_calibration(crosscheck_path: Path = CROSSCHECK) -> dict:
    raw = crosscheck_path.read_text(encoding="utf-8")
    data = json.loads(raw)
    sha = hashlib.sha256(raw.encode("utf-8")).hexdigest()
    soc = data.get("checks", {}).get("soc_top", {})
    spec = FPGASpec(noc_nodes=4)

    checks = [
        _check("compute_array_cycles",
               soc.get("ohl_post_reset_cycles"),
               soc.get("vse_compute_array_cycles"),
               soc.get("ohl_post_reset_cycles") == soc.get("vse_compute_array_cycles"),
               "OHL soc_top N data + drain cycles vs VSE ComputeArraySim.run_macs"),
        _check("pipeline_cycles",
               soc.get("ohl_post_reset_cycles"),
               soc.get("vse_pipeline_cycles"),
               soc.get("ohl_post_reset_cycles") == soc.get("vse_pipeline_cycles"),
               "OHL pipeline fill+drain vs VSE PipelineSim.run"),
        _check("sram_distinct_banks_cycles",
               soc.get("sram_distinct_cycles_ohl"),
               soc.get("sram_distinct_cycles_vse"),
               soc.get("sram_distinct_cycles_ohl") == soc.get("sram_distinct_cycles_vse"),
               "4 independent BRAM banks x 8 words concurrently"),
        _check("sram_bank_conflict_cycles",
               soc.get("sram_conflict_cycles_ohl"),
               soc.get("sram_conflict_cycles_vse"),
               soc.get("sram_conflict_cycles_ohl") == soc.get("sram_conflict_cycles_vse"),
               "same-bank serialized accesses (bank conflict)"),
        _check("router_hop_latency_cycles",
               soc.get("router_busy_cycles"),
               soc.get("vse_router_latency"),
               soc.get("router_busy_cycles") == soc.get("vse_router_latency"),
               "src=0 -> dst=2 ring hop latency"),
        _check("validate_fpga_concerns",
               True if soc.get("validate_fpga_passed") else False,
               True, bool(soc.get("validate_fpga_passed")),
               "VSE validate_fpga six scheduler/datapath/memory/routing/pipeline concerns"),
        _check("crosscheck_all_ok",
               data.get("all_ok"), True, bool(data.get("all_ok")),
               "module-level OHL netlist cross-check (SRAM/PE/router/depth0)"),
    ]
    all_pass = all(c["passed"] for c in checks)

    sf = {}
    for c in checks:
        m, p = c["measured_ohl"], c["vse_predicted"]
        if isinstance(m, (int, float)) and isinstance(p, (int, float)) and p != 0:
            sf[c["name"]] = round(m / p, 6)
    max_err = max((c["relative_error"] for c in checks
                   if isinstance(c["relative_error"], (int, float))), default=0.0)
    return {
        "schema": "ohl_vse_calibration/1",
        "status": "verified" if all_pass else "mismatch",
        "source": {
            "crosscheck": str(crosscheck_path.relative_to(ROOT)),
            "sha256": sha, "crosscheck_all_ok": bool(data.get("all_ok")),
        },
        "spec": {
            "label": spec.label(),
            "parameters": spec.report(),
            "note": "soc_top crosscheck uses FPGASpec(noc_nodes=4)",
        },
        "checks": checks,
        "calibration_factors": sf,
        "max_relative_error": round(max_err, 6),
        "energy_constants": {
            "source": "virtual_silicon/vse/silicon/process.py DEFAULT",
            "node_nm": VSE_PROCESS.node_nm,
            "mac_energy_pj": VSE_PROCESS.mac_energy_pj,
            "sram_energy_pj_per_bit": VSE_PROCESS.sram_energy_pj_per_bit,
            "note": "dynamic model only; static leakage/FPGA clock calibration pending",
        },
        "vse_consumers": [
            "vse/fpga/sim.py: ComputeArraySim.run_macs, PipelineSim.run, "
            "SRAMSim.parallel_access, NoCSim.transfer/hops",
            "vse/fpga/validate.py: validate_fpga (6 concerns)",
            "vse/fpga/spec.py: FPGASpec parameters",
        ],
        "caveats": [
            "router lowering follows NoCSim.hops (ring shorter arc), matching "
            "validate_fpga; rtl.py draft uses abs diff (upstream VSE mismatch)",
            "FPGA wall-clock / LUT / BRAM / DSP / static-power calibration "
            "requires Phase 2b toolchain + board measurement",
        ],
    }


def render_report(cal: dict) -> str:
    lines = [
        "# OHL ↔ VSE FPGA Calibration Report",
        "",
        "Generated by `fpga/vse_calibration.py` from "
        f"`{cal['source']['crosscheck']}` (sha256 `{cal['source']['sha256'][:16]}…`).",
        "",
        f"**Status:** `{cal['status']}` · **Spec:** `{cal['spec']['label']}` "
        "(soc_top check uses `noc_nodes=4`) · "
        f"**Max relative error:** `{cal['max_relative_error']}`",
        "",
        "## Parity checks (OHL gate-level netlist vs VSE predictions)",
        "",
        "| Check | OHL measured | VSE predicted | Rel. error | Result |",
        "| --- | ---: | ---: | ---: | --- |",
    ]
    for c in cal["checks"]:
        m = c["measured_ohl"]
        p = c["vse_predicted"]
        err = c["relative_error"]
        lines.append(
            f"| {c['name']} | {m} | {p} | "
            f"{err if err is not None else '-'} | "
            f"{'PASS' if c['passed'] else 'FAIL'} |")
    lines += [
        "",
        "## Calibration factors",
        "",
        "```json",
        json.dumps(cal["calibration_factors"], indent=2),
        "```",
        "",
        "## Energy constants used (VSE DEFAULT)",
        "",
        f"- node: `{cal['energy_constants']['node_nm']} nm`",
        f"- MAC energy: `{cal['energy_constants']['mac_energy_pj']} pJ/MAC`",
        "- SRAM energy: "
        f"`{cal['energy_constants']['sram_energy_pj_per_bit']} pJ/bit`",
        "- note: " + cal["energy_constants"]["note"],
        "",
        "## VSE consumers and provenance",
        "",
    ]
    for c in cal["vse_consumers"]:
        lines.append(f"- {c}")
    lines += ["", "## Caveats / remaining calibration scope", ""]
    for c in cal["caveats"]:
        lines.append(f"- {c}")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--crosscheck", default=str(CROSSCHECK))
    ap.add_argument("--out", default=str(OUT_JSON))
    ap.add_argument("--report", default=str(OUT_REPORT))
    ap.add_argument("--refresh", action="store_true",
                    help="rerun fpga/vse_crosscheck.py before calibration")
    ap.add_argument("--quiet", action="store_true", help="one-line summary only")
    args = ap.parse_args()
    cp = Path(args.crosscheck)
    if args.refresh or not cp.exists():
        subprocess.run([sys.executable, str(ROOT / "fpga" / "vse_crosscheck.py")],
                       cwd=ROOT, check=True)
    cal = build_calibration(cp)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(cal, indent=2) + "\n", encoding="utf-8")
    rep = Path(args.report)
    rep.parent.mkdir(parents=True, exist_ok=True)
    rep.write_text(render_report(cal), encoding="utf-8")
    if args.quiet:
        print(f"[calibration] status={cal['status']} "
              f"max_relative_error={cal['max_relative_error']} -> {out}")
    else:
        print(f"[calibration] status={cal['status']} max_relative_error="
              f"{cal['max_relative_error']} -> {out}")
        print(f"[calibration] report -> {rep}")
    return 0 if cal["status"] == "verified" else 1


if __name__ == "__main__":
    raise SystemExit(main())
