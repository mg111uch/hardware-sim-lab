#!/usr/bin/env python3
"""Tiny transformer VSE baseline for the OHL LLM accelerator path.

This is the design-time oracle required before wiring transformer ops in OHL:
one fixed small decoder-only model, an OHL-like hardware proxy, and the
per-mode cycle / memory / energy / area numbers that later C golden tests
and NPU/SRAM implementations must match or explain.

Usage (from hardware_sim_lab):
    conda run -n myenv python benchmarks/tiny_transformer_vse.py
    conda run -n myenv python benchmarks/tiny_transformer_vse.py --json
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "virtual_silicon"))

from vse.compiler.compiler import (  # noqa: E402
    CompileOptions,
    compile_transformer,
    execute,
)
from vse.models.config import TransformerConfig  # noqa: E402
from vse.models.transformer import TransformerModel  # noqa: E402
from vse.workload import HardwareConfig  # noqa: E402

# Fixed tiny decoder-only contract. All dims are multiples of the NPU4 4x4
# tile; D/H = head_dim = 4 so attention fits one tile per head.
TINY = {
    "hidden_dim": 16,
    "num_heads": 4,
    "intermediate_dim": 32,
    "num_layers": 2,
    "sequence_length": 8,
    "weight_bits": 4,
    "activation_bits": 8,
    "kv_bits": 8,
    "gated_mlp": True,
}

# OHL proxy: 4 PEs x 1 MAC/cycle, 1 GHz, 2-byte (16-bit) memory port,
# 4 KiB SRAM, one bank, transfer depth 4 for double buffering.
OHL_HW = {
    "num_pes": 4,
    "macs_per_pe_per_cycle": 1,
    "memory_bytes_per_cycle": 2,
    "frequency_hz": 1.0e9,
    "sram_bytes": 4096,
    "pipeline_latency": 0,
    "banks": 1,
    "hbm_bytes_per_cycle": 2,
    "sram_bytes_per_cycle": 2,
    "dma_bytes_per_cycle": 2,
    "weight_chunks": 4,
    "noc_topology": "ring",
    "noc_nodes": 1,
    "sram_model": "analytical",
    "sram_ports": 1,
    "sram_bits_per_access": 16,
    "num_tiles": 1,
    "arch_family": "scalar",
}


def build_model() -> TransformerModel:
    cfg = TransformerConfig(
        hidden_dim=TINY["hidden_dim"],
        num_heads=TINY["num_heads"],
        intermediate_dim=TINY["intermediate_dim"],
        head_dim=TINY["hidden_dim"] // TINY["num_heads"],
        weight_bits=TINY["weight_bits"],
        activation_bits=TINY["activation_bits"],
        kv_bits=TINY["kv_bits"],
        gated_mlp=TINY["gated_mlp"],
    )
    return TransformerModel(cfg, num_layers=TINY["num_layers"])


def op_breakdown() -> dict:
    """Decode-step MAC counts per transformer op (one token, context=seq)."""
    d = TINY["hidden_dim"]
    h = TINY["num_heads"]
    hd = d // h
    inter = TINY["intermediate_dim"]
    seq = TINY["sequence_length"]
    layers = TINY["num_layers"]
    attn = {
        "qkv_projection_macs": 3 * d * d,
        "attention_score_macs": h * seq * hd,
        "attention_value_macs": h * seq * hd,
        "output_projection_macs": d * d,
    }
    mlp = {
        "gate_projection_macs": d * inter,
        "up_projection_macs": d * inter,
        "down_projection_macs": inter * d,
    }
    per_layer = sum(attn.values()) + sum(mlp.values())
    return {
        "attention_per_layer": attn,
        "mlp_per_layer": mlp,
        "attention_macs_per_layer": sum(attn.values()),
        "mlp_macs_per_layer": sum(mlp.values()),
        "macs_per_layer": per_layer,
        "macs_all_layers": per_layer * layers,
    }


def run_mode(model: TransformerModel, mode: str) -> dict:
    hw = HardwareConfig(**OHL_HW)
    opts = CompileOptions(
        weight_bits=TINY["weight_bits"],
        activation_bits=TINY["activation_bits"],
        kv_bits=TINY["kv_bits"],
        fusion=True,
    )
    program = compile_transformer(
        model,
        sequence_length=TINY["sequence_length"],
        config=hw,
        options=opts,
        mode=mode,
    )
    result = execute(program).report()
    return {
        "tokens": result["tokens"],
        "total_cycles": result["total_cycles"],
        "latency_us": result["latency_us"],
        "tokens_per_second": result["tokens_per_second"],
        "total_macs": result["total_macs"],
        "total_memory_bytes": result["total_memory_bytes"],
        "compute_utilization": result["compute_utilization"],
        "memory_utilization": result["memory_utilization"],
        "benchmark": {
            "compute_cycles": result["benchmark"]["compute_cycles"],
            "memory_cycles": result["benchmark"]["memory_cycles"],
            "memory_bound": result["benchmark"]["memory_bound"],
            "compute_bound": result["benchmark"]["compute_bound"],
            "required_bandwidth_GBps": result["benchmark"]["required_bandwidth_GBps"],
        },
        "energy": {
            "compute_energy_uj": result["power"]["compute_energy_uj"],
            "memory_energy_uj": result["power"]["memory_energy_uj"],
            "total_energy_uj": result["power"]["total_energy_uj"],
            "energy_per_token_uj": result["power"]["energy_per_token_uj"],
        },
        "area_mm2": result["area"]["total_area_mm2"],
    }


def baseline() -> dict:
    model = build_model()
    return {
        "schema": "ohl_tiny_transformer_vse/1",
        "config": TINY,
        "hardware": OHL_HW,
        "model": {
            "head_dim": TINY["hidden_dim"] // TINY["num_heads"],
            "parameter_count": model.parameter_count(),
            "weight_bytes": model.parameter_bytes(),
        },
        "decode_ops": op_breakdown(),
        "modes": {
            "decode": run_mode(model, "decode"),
            "prefill": run_mode(model, "prefill"),
        },
    }


def print_human(doc: dict) -> None:
    c, m = doc["config"], doc["model"]
    print("OHL TINY TRANSFORMER — VSE BASELINE")
    print("=" * 52)
    print(
        f"model: D={c['hidden_dim']} H={c['num_heads']} "
        f"head_dim={m['head_dim']} I={c['intermediate_dim']} "
        f"L={c['num_layers']} seq={c['sequence_length']}"
    )
    print(
        f"precision: w{c['weight_bits']} a{c['activation_bits']} "
        f"kv{c['kv_bits']}; params={m['parameter_count']} "
        f"weights={m['weight_bytes']} B"
    )
    hw = doc["hardware"]
    print(
        f"OHL proxy: {hw['num_pes']} PE x "
        f"{hw['macs_per_pe_per_cycle']} MAC/cyc, "
        f"{hw['memory_bytes_per_cycle']} B/cyc, "
        f"SRAM={hw['sram_bytes']} B, {hw['banks']} bank"
    )
    print()
    print("DECODE PER-TOKEN OPS (one layer):")
    for k, v in doc["decode_ops"]["attention_per_layer"].items():
        print(f"  {k:30s} {v:>8d}")
    for k, v in doc["decode_ops"]["mlp_per_layer"].items():
        print(f"  {k:30s} {v:>8d}")
    print()
    print("VSE COMPILE+EXECUTE:")
    for mode, r in doc["modes"].items():
        b, e = r["benchmark"], r["energy"]
        print(
            f"  {mode:7s} tokens={r['tokens']:>2d} "
            f"cycles={r['total_cycles']:>6d} "
            f"MACs={r['total_macs']:>6d} "
            f"mem={r['total_memory_bytes']:>6d} B "
            f"compute_util={r['compute_utilization'] * 100:5.1f}% "
            f"memory_util={r['memory_utilization'] * 100:5.1f}% "
            f"energy={e['total_energy_uj']:.6f} uJ "
            f"area={r['area_mm2']:.6f} mm2"
        )
        print(
            f"          compute_cycles={b['compute_cycles']} "
            f"memory_cycles={b['memory_cycles']} "
            f"bound={'memory' if b['memory_bound'] else 'compute'}"
        )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    args = ap.parse_args()
    doc = baseline()
    if args.json:
        print(json.dumps(doc, indent=2))
    else:
        print_human(doc)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
