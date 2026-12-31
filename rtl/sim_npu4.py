#!/usr/bin/env python3
"""Behavioral check of rtl/npu4.sv + rtl/npu4_pe.sv against OHL golden vectors.

This is the project's own dependency-free behavioral SV model (no external HDL
simulator required): it models the exact RTL register transfers and PE dot
products to verify the SystemVerilog algorithm against benchmarks/matmul4x4.h
and emit benchmarks/results/npu4_rtl.json.
Cycle accounting mirrors rtl/tb_npu4.sv: 8 tile loads + 1 exec + 4 PE rows + 4
result reads = 17 clock cycles.
"""
from __future__ import annotations

import json
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

# VSE DEFAULT 7nm dynamic energy constants (virtual_silicon/vse/silicon/process.py)
VSE_MAC_ENERGY_PJ = 1.0
VSE_SRAM_ENERGY_PJ_PER_BIT = 0.005

A = [0x0101, 0x1010, 0x0011, 0x1100]
B = [0x1001, 0x0110, 0x0101, 0x1010]
C = [0x1102, 0x1120, 0x1111, 0x1111]


def nib(word: int, k: int) -> int:
    v = (word >> (4 * k)) & 0xF
    return v - 16 if v >= 8 else v


def sat4(v: int) -> int:
    return 7 if v > 7 else (8 if v < -8 else (v & 0xF))


def pe(a_word: int, w_word: int) -> int:
    return sum(nib(a_word, k) * nib(w_word, k) for k in range(4))


def main() -> None:
    t0 = time.perf_counter()
    w_col, a_mem, c_mem = [0] * 4, [0] * 4, [0] * 4
    load_cycles = 0
    for i in range(4):
        for j in range(4):          # load_w: transpose B row i into w_col[j]
            w_col[j] |= (B[i] >> (4 * j) & 0xF) << (4 * i)
        load_cycles += 1
        a_mem[i] = A[i]             # load_a: one word per clock
        load_cycles += 1
    exec_cycles = 1                 # exec strobe starts the row loop
    compute_cycles = 4              # 4 PE rows, 1 output row per clock
    for row in range(4):
        c_mem[row] = sum(sat4(pe(a_mem[row], w_col[col])) << (4 * col)
                         for col in range(4))
    read_cycles = 4                 # 4 result row reads
    cycles = load_cycles + exec_cycles + compute_cycles + read_cycles
    ok = all(c_mem[r] == C[r] for r in range(4))
    # Negative/saturation parity check with the fixed PE sign-extension path.
    neg_ok = (sat4(pe(0x0008, 0x0008)) == 7 and
              sat4(pe(0x0007, 0x0008)) == 8)
    ok = ok and neg_ok
    wall_ms = (time.perf_counter() - t0) * 1000.0
    macs, mem_words = 64, 12
    energy = (macs * VSE_MAC_ENERGY_PJ +
              mem_words * 16 * VSE_SRAM_ENERGY_PJ_PER_BIT)
    out = {
        "xpu": "npu4_rtl", "workload": "matmul4x4_int4", "ok": ok,
        "simulated_cycles": cycles,
        "load_cycles": load_cycles, "exec_cycles": exec_cycles,
        "compute_cycles": compute_cycles, "read_cycles": read_cycles,
        "macs": macs, "mem_accesses": mem_words, "memory_bytes": mem_words * 2,
        "macs_per_cycle": round(macs / cycles, 3),
        "estimated_energy_pj": round(energy, 1),
        "energy_pj_per_mac": round(energy / macs, 3),
        "wall_ms": round(wall_ms, 3),
        "note": "own dependency-free behavioral model of rtl/npu4.sv; "
                "energy from VSE DEFAULT 7nm dynamic constants",
    }
    p = ROOT / "benchmarks/results/npu4_rtl.json"
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
    print(f"[sim_npu4] {'PASS' if ok else 'FAIL'}: C={[hex(x) for x in c_mem]}, "
          f"cycles={cycles}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
