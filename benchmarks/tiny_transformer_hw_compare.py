#!/usr/bin/env python3
"""Compare OHL hardware tiny-transformer benchmark against VSE baseline.

Runs build/tiny_transformer_bench, loads the VSE baseline from
tiny_transformer_vse.py, and applies the VSE DEFAULT silicon power/area model
to the measured OHL activity. Emits a Markdown table and writes calibration
factors to benchmarks/tiny_transformer_hw_calibration.json.

Usage (from hardware_sim_lab):
    make build/tiny_transformer_bench
    conda run -n myenv python benchmarks/tiny_transformer_hw_compare.py
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
BENCH = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "virtual_silicon"))
sys.path.insert(0, str(BENCH))

from tiny_transformer_vse import baseline as vse_baseline  # noqa: E402
from vse.silicon.area import estimate_area  # noqa: E402
from vse.silicon.power import estimate_power  # noqa: E402
from vse.silicon.process import DEFAULT as TECH  # noqa: E402

CLOCK_HZ = 1e9
CALIB_OUT = BENCH / "tiny_transformer_hw_calibration.json"
# OHL proxy shared with tiny_transformer_vse.py.
CHIP = SimpleNamespace(num_pes=4, macs_per_pe=1, sram_bytes=4096, noc_nodes=1)


def hw_bench() -> dict:
    exe = ROOT / "build" / "tiny_transformer_bench"
    if not exe.exists():
        raise SystemExit(f"missing {exe}; run `make build/tiny_transformer_bench`")
    raw = subprocess.check_output([str(exe)], text=True)
    return json.loads(raw)


def hw_energy_area(row: dict) -> dict:
    cycles = int(row["cycles"])
    macs = int(row["total_macs"])
    tokens = int(row["tokens"])
    dma_bytes = int(row["dma_words"]) * 2
    sram_read_bytes = (int(row["gemm_words"]) + int(row["sram_reads"])) * 2
    sram_write_bytes = int(row["sram_writes"]) * 2
    latency_s = cycles / CLOCK_HZ
    result = SimpleNamespace(
        total_macs=macs,
        memory_traffic={
            "hbm_read_bytes": dma_bytes,
            "hbm_write_bytes": 0,
            "sram_read_bytes": sram_read_bytes,
            "sram_write_bytes": sram_write_bytes,
        },
        noc={"bytes": 0},
        tokens=tokens,
        latency_seconds=latency_s,
        tokens_per_second=tokens / latency_s if latency_s else 0.0,
    )
    power = estimate_power(result, tech=TECH, chip=CHIP)
    area = estimate_area(CHIP, TECH)
    return {
        "cycles": cycles,
        "total_macs": macs,
        "memory_bytes": int(row["memory_bytes"]),
        "dma_bytes": dma_bytes,
        "sram_bytes": sram_read_bytes + sram_write_bytes,
        "latency_us": latency_s * 1e6,
        "tokens_per_second": result.tokens_per_second,
        "energy_uj": power.total_energy_uj,
        "compute_energy_uj": power.compute_energy_uj,
        "memory_energy_uj": power.memory_energy_uj,
        "area_mm2": area.total_area_mm2,
        "average_power_watts": power.average_power_watts,
    }


def main() -> int:
    hw = hw_bench()
    vse = vse_baseline()
    if hw.get("logits_fnv1a32") != 3233332867:
        raise SystemExit("hardware logits checksum mismatch")
    doc = {
        "schema": "ohl_tiny_transformer_hw_compare/1",
        "note": (
            "OHL activity measured by build/tiny_transformer_bench; energy/area "
            "use VSE DEFAULT 7nm model with DMA=HBM traffic and "
            "GEMM/tile+SRAM traffic as SRAM; VSE baseline from "
            "tiny_transformer_vse.py. Decode row includes one weight DMA load."
        ),
        "hardware": {
            "prefill": hw_energy_area(hw["prefill"]),
            "decode": hw_energy_area(hw["decode"]),
        },
        "vse": {},
        "calibration_factors": {},
    }
    dec = hw["decode"]
    resident = dict(dec)
    resident["cycles"] = dec["token_cycles"]
    resident["memory_bytes"] = dec["memory_bytes"] - dec["dma_words"] * 2
    resident["dma_words"] = 0
    doc["hardware"]["decode_resident"] = hw_energy_area(resident)
    for mode in ("prefill", "decode", "decode_resident"):
        vr = vse["modes"]["decode" if mode.startswith("decode") else mode]
        h = doc["hardware"][mode]
        v = {
            "cycles": vr["total_cycles"],
            "total_macs": vr["total_macs"],
            "memory_bytes": vr["total_memory_bytes"],
            "energy_uj": vr["energy"]["total_energy_uj"],
            "compute_energy_uj": vr["energy"]["compute_energy_uj"],
            "memory_energy_uj": vr["energy"]["memory_energy_uj"],
            "area_mm2": vr["area_mm2"],
            "tokens_per_second": vr["tokens_per_second"],
        }
        doc["vse"][mode] = v
        doc["calibration_factors"][mode] = {
            "cycles_factor": round(h["cycles"] / v["cycles"], 4),
            "memory_factor": round(h["memory_bytes"] / v["memory_bytes"], 4),
            "energy_factor": round(h["energy_uj"] / v["energy_uj"], 4),
            "area_factor": round(h["area_mm2"] / v["area_mm2"], 4),
            "macs_factor": round(h["total_macs"] / v["total_macs"], 4),
        }

    # GPU4 comparator: same 14 batched GEMM shapes, reference-checked outputs.
    npu_gemm_cycles = int(hw["prefill"]["gemm_cycles"])
    npu_gemm_words = int(hw["prefill"]["gemm_words"])
    doc["gpu4_comparator"] = []
    for row in hw.get("gpu4", []):
        chip = SimpleNamespace(num_pes=int(row["lanes"]), macs_per_pe=4,
                               sram_bytes=32, noc_nodes=1)
        cycles = int(row["cycles"])
        mem_bytes = int(row["gemm_words"]) * 2
        latency_s = cycles / CLOCK_HZ
        result = SimpleNamespace(
            total_macs=int(row["gemm_macs"]),
            memory_traffic={"sram_read_bytes": mem_bytes,
                            "sram_write_bytes": 0},
            noc={"bytes": 0},
            tokens=1,
            latency_seconds=latency_s,
            tokens_per_second=1.0 / latency_s if latency_s else 0.0,
        )
        power = estimate_power(result, tech=TECH, chip=chip)
        area = estimate_area(chip, TECH)
        doc["gpu4_comparator"].append({
            "mode": row["mode"],
            "lanes": int(row["lanes"]),
            "thread_blocks": int(row["thread_blocks"]),
            "ok": int(row["ok"]) == 1,
            "checksum": int(row["checksum"]),
            "cycles": cycles,
            "cycles_vs_npu_gemm": round(cycles / npu_gemm_cycles, 4),
            "gemm_macs": int(row["gemm_macs"]),
            "gemm_words": int(row["gemm_words"]),
            "memory_bytes": mem_bytes,
            "words_vs_npu_gemm": round(int(row["gemm_words"]) / npu_gemm_words, 4),
            "energy_uj": power.total_energy_uj,
            "area_mm2": area.total_area_mm2,
        })
    # GPU4 full transformer engine (same SRAM/DMA/fused ReGLU/attention path).
    npu_pre_cycles = int(hw["prefill"]["cycles"])
    npu_dec_token = int(hw["decode"]["token_cycles"])
    doc["gpu4_full_engine"] = []
    for row in hw.get("gpu4_full", []):
        lanes = int(row["lanes"])
        blocks = int(row["thread_blocks"])
        chip = SimpleNamespace(num_pes=lanes, macs_per_pe=4,
                               sram_bytes=4096, noc_nodes=1)
        pre_cycles = int(row["prefill_cycles"])
        pre_mem = int(row["prefill_memory_bytes"])
        pre_dma = int(row["prefill_dma_words"]) * 2
        pre_sram = pre_mem - pre_dma
        pre_tokens = 8
        lat = pre_cycles / CLOCK_HZ
        pre_res = SimpleNamespace(
            total_macs=int(row["prefill_total_macs"]),
            memory_traffic={"hbm_read_bytes": pre_dma,
                            "hbm_write_bytes": 0,
                            "sram_read_bytes": pre_sram,
                            "sram_write_bytes": 0},
            noc={"bytes": 0}, tokens=pre_tokens,
            latency_seconds=lat,
            tokens_per_second=pre_tokens / lat if lat else 0.0,
        )
        pre_p = estimate_power(pre_res, tech=TECH, chip=chip)
        area = estimate_area(chip, TECH)
        dec_cycles = int(row["decode_cycles"])
        dec_token = int(row["decode_token_cycles"])
        dec_mem = int(row["decode_memory_bytes"])
        dec_res = SimpleNamespace(
            total_macs=int(row["decode_macs"]) + int(row["decode_attention_macs"]),
            memory_traffic={"hbm_read_bytes": pre_dma,
                            "hbm_write_bytes": 0,
                            "sram_read_bytes": max(0, dec_mem - pre_dma),
                            "sram_write_bytes": 0},
            noc={"bytes": 0}, tokens=1,
            latency_seconds=dec_cycles / CLOCK_HZ,
            tokens_per_second=CLOCK_HZ / dec_cycles if dec_cycles else 0.0,
        )
        dec_p = estimate_power(dec_res, tech=TECH, chip=chip)
        doc["gpu4_full_engine"].append({
            "lanes": lanes,
            "thread_blocks": blocks,
            "ok": bool(row["ok"]),
            "checksum": int(row["checksum"]),
            "prefill_cycles": pre_cycles,
            "prefill_cycles_vs_npu": round(pre_cycles / npu_pre_cycles, 4),
            "prefill_memory_bytes": pre_mem,
            "prefill_energy_uj": pre_p.total_energy_uj,
            "prefill_tokens_per_second": pre_res.tokens_per_second,
            "prefill_area_mm2": area.total_area_mm2,
            "decode_token_cycles": dec_token,
            "decode_token_cycles_vs_npu": round(dec_token / npu_dec_token, 4),
            "decode_cycles": dec_cycles,
            "decode_memory_bytes": dec_mem,
            "decode_energy_uj": dec_p.total_energy_uj,
        })
    CALIB_OUT.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")

    print("| Mode | Metric | VSE baseline | OHL hardware | Ratio |")
    print("| --- | --- | ---: | ---: | ---: |")
    for mode in ("prefill", "decode", "decode_resident"):
        v = doc["vse"]["decode" if mode.startswith("decode") else mode]
        h = doc["hardware"][mode]
        for key, label, fmt in (
            ("cycles", "cycles", "{:.0f}"),
            ("total_macs", "MACs", "{:.0f}"),
            ("memory_bytes", "memory bytes", "{:.0f}"),
            ("energy_uj", "energy (uJ)", "{:.6f}"),
            ("area_mm2", "area (mm2)", "{:.6f}"),
            ("tokens_per_second", "tokens/s", "{:.1f}"),
        ):
            ratio = h[key] / v[key] if v[key] else 0.0
            print(f"| {mode} | {label} | {fmt.format(v[key])} | "
                  f"{fmt.format(h[key])} | {ratio:.3f} |")
    print("\nGPU4 GEMM-only comparator (same 14 GEMM shapes, reference-checked):")
    print("| Config | Cycles | vs NPU GEMM | Words | vs NPU GEMM | Energy (uJ) | Area (mm2) |")
    print("| --- | ---: | ---: | ---: | ---: | ---: | ---: |")
    for g in doc["gpu4_comparator"]:
        print(f"| {g['lanes']}-lane/{g['thread_blocks']}blk | {g['cycles']} | "
              f"{g['cycles_vs_npu_gemm']:.3f} | {g['gemm_words']} | "
              f"{g['words_vs_npu_gemm']:.3f} | {g['energy_uj']:.6f} | "
              f"{g['area_mm2']:.6f} |")
    print(f"NPU GEMM-only reference: cycles {npu_gemm_cycles}, "
          f"words {npu_gemm_words}, MACs {int(hw['prefill']['gemm_macs'])}")

    if doc.get("gpu4_full_engine"):
        print("\nGPU4 full transformer engine (same SRAM/DMA/fusion/attention):")
        print("| Config | Prefill cycles | vs NPU | Memory B | Energy uJ | "
              "Decode token cyc | Area mm2 |")
        print("| --- | ---: | ---: | ---: | ---: | ---: | ---: |")
        for g in doc["gpu4_full_engine"]:
            print(f"| {g['lanes']}-lane/{g['thread_blocks']}blk | "
                  f"{g['prefill_cycles']} | {g['prefill_cycles_vs_npu']:.3f} | "
                  f"{g['prefill_memory_bytes']} | {g['prefill_energy_uj']:.6f} | "
                  f"{g['decode_token_cycles']} | {g['prefill_area_mm2']:.6f} |")
        print(f"NPU full engine reference: prefill {npu_pre_cycles} cycles, "
              f"decode token {npu_dec_token} cycles")
    print(f"\nWrote {CALIB_OUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
