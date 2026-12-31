# Roadmap — Remaining & Future Work

All implemented milestones now live in [README.md](README.md): OHL-16 CPU +
guest OS, NPU4, GPU4, FPGA/SystemVerilog netlists and programmable fabric,
CPU-attached programmable FPGA, TSU p-bits, 2-qubit QPU, unified XPU circuit,
VSE lowering/calibration and benchmarks. This file tracks only work ahead.

## Phase 2b — FPGA/SystemVerilog & board HIL (in progress)

- Continue the **dependency-free own checker** path (`rtl/check_sv.py`,
  `rtl/sim_npu4.py`); no external HDL simulator is required.
- Add `rtl/cpu16.sv` and extend structural/behavioral checks against OHL
  goldens; later add optional qubit/QPU controller RTL.
- When an FPGA board/toolchain is available: synthesize CPU16 + NPU4 (and
  fabric/QPU controller), run hardware-in-the-loop diff vs OHL, and feed
  measured clock/LUT/BRAM/DSP resources into VSE area/timing estimates.

## Phase 3 — GPU4 optional follow-ups

Core SIMT features, tiling, barriers, thread blocks, vecadd and full VSE
energy/area comparison are complete. Optional:
- Browser UI: lane-state viewer, shared-memory heatmap, kernel trace.
- Richer SIMT warp/occupancy scheduling model.

## Phase 4 — Cache, DMA, and system integration

- Direct-mapped / 2-way cache between CPU16 and shared bus; DMA engine for
  bulk SRAM ↔ disk transfers; `Bus16` arbitration (`SIG_Z` / `SIG_X`).
- Unified memory map for CPU16, SRAM tiles, NPU, GPU, FPGA, TSU, QPU;
  extend `AddrDecoder16` and guest BIOS with DMA commands.

## Phase 5 — Alternative computing calibration

- **TSU p-bits** and **2-qubit QPU** are implemented (`tsu/`, `quantum/`).
- Remaining: calibrated p-bit and qubit energy/area models vs deterministic
  CMOS; optional noise/decoherence expansion; scale qubit count/algorithms;
  map tiny qubit controller to FPGA RTL.

## Phase 5b — Tiny transformer LLM path (priority)

Contract, C golden reference, deterministic vectors, JSON export, NPU4 tiled
GEMM, SRAM/DMA/fused activation, layer-by-layer transformer execution,
end-to-end VSE-calibrated benchmark, both traffic optimization passes,
GPU4 GEMM comparator and GPU4 full-engine evaluation are done
(`TINY_TRANSFORMER.md`, `llm/tiny_*.{h,c}`, `memory/sram_tiles.{h,c}`,
`npu/npu4.{h,c}`, `gpu/gpu4.{h,c}`, `tests/test_npu_tiled.c`,
`tests/test_gpu_gemm.c`, `tests/test_tiny_accel.c`, `tests/test_tiny_hw.c`,
`tests/test_tiny_gpu_hw.c`, `tests/golden/tiny_transformer.json`,
`benchmarks/tiny_transformer_hw_compare.py`,
`benchmarks/tiny_transformer_hw_calibration.json`); VSE baseline reproduces
with `benchmarks/tiny_transformer_vse.py`. Guest `tiny` prints the fused MLP
demo, layer outputs and ARGMAX on SCREEN16. Engine decision: NPU4 stays
default (memory/area/CPU path); GPU4 full backend available for latency-first
(8-lane prefill 8,704 vs NPU 9,888 cycles). Remaining work in order:

1. **Optional residual traffic work:** memory calibration is still 2.08×
   prefill / 1.95× decode; target SIMD requantization/packing and shared
   buffer traffic, re-running `benchmarks/tiny_transformer_hw_compare.py`.
2. **Optional pretrained checkpoint (later):** only after the synthetic path
   is stable, export a genuinely tiny GPT-compatible pretrained model
   (TinyStories/SmolLM-class) offline to INT4 weights + small tokenizer,
   with no Python runtime dependency in C. HuggingFace is a weight/reference
   source only; GPT Nano/nanoGPT-scale models are out of scope until the
   synthetic contract passes.
3. **Scale-out:** extend to larger tiny-model dimensions and a full mini SoC
   (`CPU16 + NPU4 + GPU4 + FPGA + TSU + QPU`) with shared SRAM/DMA; choose
   NPU4 or GPU4 backend per deployment priority.

## Phase 6 — Experimental AI mini SoC

- Combine `CPU16 + NPU4 + GPU4 + FPGA + TSU + QPU` on a shared address map
  with shared SRAM and DMA; run the fixed tiny LLM kernel chain from Phase 5b.
- Synthesize the complete mini SoC in SystemVerilog and run on an FPGA board
  as end-to-end hardware-in-the-loop demonstration.
- Feed measured OHL cycle/memory/energy and FPGA resources into
  `virtual_silicon`; compare model-specific silicon vs programmable GPU.
- **Long-term VSE gate:** any reported tokens/sec must pass compute, SRAM
  bandwidth/banking, NoC, wire, clock, power, thermal and area checks.

## Guiding principles

1. **One C core as reference** — diff every hardware stage (including RTL)
   against a C reference.
2. **Simulated cycles reported separately from wall-clock time.**
3. **No third-party runtime libraries** — strict C11 + plain JS/WASM.
4. **VSE discipline** — separate algorithmic savings from physical silicon.
