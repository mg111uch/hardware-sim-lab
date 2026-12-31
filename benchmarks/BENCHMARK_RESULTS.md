# XPU Benchmark Results — NPU4 and GPU4 (4×4 INT4 matmul)

Generated from `benchmarks/results/*.json` via
`./build/xpu_bench && python3 rtl/sim_npu4.py && python3 benchmarks/bench_report.py`.
Canonical workload: `benchmarks/matmul4x4.h` (signed INT4 A/B/C, 64 MACs per
4×4 tile). Batch workloads repeat independent 4×4 tiles: `batch8` = 512 MACs
(8×8 MAC-equivalent), `batch64` = 4096 MACs (16×16 MAC-equivalent). Phase 3
GPU tiled kernels add true 8×8/16×16 K-accumulated matmul with shared/global
memory, thread blocks and barriers; NPU K-accumulation remains Phase 4 work.

## Results (latest run)

| XPU | WORKLOAD | OK | CYCLES | LOAD | EXEC | COMP | READ | MACS | MAC/CYC | MEM_W | ENERGY_pJ | E/MAC_pJ | WALL_MS |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| cpu16_sw | matmul4x4_int4 | OK | 344 | 8 | 0 | 320 | 16 | 64 | 0.186 | 24 | 65.9 | 1.030 | 0.000 |
| cpu16_sw | matmul4x4_batch8 | OK | 2584 | 8 | 0 | 2560 | 16 | 512 | 0.198 | 192 | 527.4 | 1.030 | 0.001 |
| cpu16_sw | matmul4x4_batch64 | OK | 20504 | 8 | 0 | 20480 | 16 | 4096 | 0.200 | 1536 | 4218.9 | 1.030 | 0.007 |
| npu4 | matmul4x4_int4 | OK | 17 | 8 | 1 | 4 | 4 | 64 | 3.765 | 12 | 65.0 | 1.015 | 0.001 |
| npu4 | matmul4x4_batch8 | OK | 136 | 64 | 8 | 32 | 32 | 512 | 3.765 | 96 | 519.7 | 1.015 | 0.006 |
| npu4 | matmul4x4_batch64 | OK | 1088 | 512 | 64 | 256 | 256 | 4096 | 3.765 | 768 | 4157.4 | 1.015 | 0.049 |
| gpu4 | matmul4x4_int4 | OK | 17 | 8 | 1 | 4 | 4 | 64 | 3.765 | 12 | 65.0 | 1.015 | 0.001 |
| gpu4 | matmul4x4_batch8 | OK | 136 | 64 | 8 | 32 | 32 | 512 | 3.765 | 96 | 519.7 | 1.015 | 0.006 |
| gpu4 | matmul4x4_batch64 | OK | 1088 | 512 | 64 | 256 | 256 | 4096 | 3.765 | 768 | 4157.4 | 1.015 | 0.051 |
| npu4_rtl | matmul4x4_int4 | OK | 17 | 8 | 1 | 4 | 4 | 64 | 3.765 | 12 | 65.0 | 1.015 | 0.040 |

Notes:
- `CYCLES` = `LOAD + EXEC + COMP + READ` (17 per 4×4 tile: 8 bus load words,
  1 exec strobe, 4 PE/SIMT rows, 4 result reads).
- `WALL_MS` is host simulation wall time per workload, reported separately
  from simulated cycles (OHL rule); it is noisy and not used for comparisons.
- `ENERGY_pJ` uses the VSE DEFAULT 7 nm dynamic model
  (`virtual_silicon/vse/silicon/process.py`): 1.0 pJ/MAC + 0.005 pJ/SRAM-bit.
  It does not include leakage/clock/FPGA effects yet (Phase 5); NPU4 and GPU4
  tie because they perform identical MACs and bus words on this workload.
- `cpu16_sw` is a modeled software reference loop (5 instr/MAC; real
  `LOAD_MEM`/`STORE_MEM` ISA is Phase 4), so its row is not an ISA measurement.

## What changed in this benchmark round

1. **NPU4 cycle accounting fixed:** `npu/npu4.c` now runs 4 PE-array rows
   (4 compute cycles, 16 MACs/cycle) instead of counting one cycle per MAC
   (previously 76 cycles). `rtl/sim_npu4.py` now matches `rtl/tb_npu4.sv`
   (17 cycles: was 13 because load_a cycles were omitted). C and RTL agree at
   17 total cycles.
2. **Per-cycle state machines:** both `npu4_clock` and `gpu4_clock` step one
   output row per clock after the exec strobe; the C APIs also keep a
   synchronous helper for host/CPU-BIOS use. Load pointers wrap modulo 4 like
   the RTL 2-bit pointers, so components can run repeated/tiled workloads.
3. **INT4 output saturation parity:** C models now clamp outputs to `[-8,7]`
   like `rtl/npu4.sv` `sat4`; round-trip tests cover +64 → +7 and -56 → -8.
   Fixed a real RTL bug in `rtl/npu4_pe.sv` where `$signed({8'd0, nib})`
   zero-extended signed nibbles (wrong for negative inputs).
4. **VSE-calibrated energy:** arbitrary cycle constants (0.25/0.4 pJ) replaced
   by VSE DEFAULT 7 nm `mac_energy_pj` + `sram_energy_pj_per_bit`.
5. **Benchmark suite expanded:** cycle breakdown, memory bytes, MAC/cycle,
   energy/MAC, batched wall-clock, and `batch8`/`batch64` workloads; report
   supports `--markdown` and `--json`.

## Load overhead and remaining improvements

For the 4×4 tile, 12 of 17 cycles (70.6%) are bus traffic: 8 load + 4 read;
only 4 cycles (23.5%) are compute. On a 16-bit shared data bus this is the
minimum for 8 input words + 4 output words; cutting it needs architectural
work:
- **Double-buffer prefetch:** load the next tile during the 4 compute cycles
  (needs dual A/W tile banks); overlaps up to 4 load cycles on tiled runs.
- **Wider bus / DMA:** 32-bit transfers or burst DMA would halve load/read
  cycles; requires new CPU16 bus signals and guest ISA support.
- **K-accumulation (GPU done, NPU pending):** GPU4 tiled kernels accumulate K
  tiles in registers; NPU4 still uses independent 4×4 tiles (Phase 4 work).
- **GPU4 fidelity (Phase 3):** shared/global memory, thread blocks, barrier,
  configurable 4/8 lanes and true 8×8/16×16 tiled kernels implemented.
- **VSE area/timing calibration:** energy/area compare added in
  `benchmarks/vse_xpu_compare.py`; layout/area proxy caveat below;
  FPGA LUT/BRAM/DSP/clock calibration remains Phase 2b/5.
- **Real CPU16 cycles:** implement `LOAD_MEM`/`STORE_MEM` to replace the
  modeled `cpu16_sw` row.

## Phase 3 GPU tiled + VSE energy/area compare (2026-12-29)

True tiled matmul results (`gpu4` 4 lanes / `gpu8` 8 lanes) with shared
memory + barrier accounting (`LOAD/EXEC/COMP/READ` map to
stage/barrier/compute/store cycles; `MEM_W` = global + shared words):

| XPU | Workload | Cycles | Load | Barrier | Compute | Store | MACs | MAC/cyc | Mem_W | E_pJ | Area_mm2 |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| gpu4 | matmul8x8_int4_tiled | 120 | 64 | 8 | 32 | 16 | 512 | 4.267 | 352 | 540.2 | 0.0792 |
| gpu4 | matmul16x16_int4_tiled | 896 | 512 | 64 | 256 | 64 | 4096 | 4.571 | 2560 | 4300.8 | 0.0792 |
| gpu8 | matmul8x8_int4_tiled | 96 | 64 | 8 | 16 | 8 | 512 | 5.333 | 352 | 540.2 | 0.0984 |
| gpu8 | matmul16x16_int4_tiled | 736 | 512 | 64 | 128 | 32 | 4096 | 5.565 | 2560 | 4300.8 | 0.0984 |
| gpu4 | vecadd16_int16 | 17 | 8 | 1 | 4 | 4 | 0 | — | 112 | 9.0 | 0.0792 |
| npu4 | matmul4x4_batch64 | 1088 | 512 | 64 | 256 | 256 | 4096 | 3.765 | 768 | 4157.4 | 0.0792 |

- Tiled GPU cuts 16×16 cycles vs independent-tile batch64 (896 vs 1088 for
  4-lane; 736 vs 1088 for 8-lane) by accumulating K and writing each output
  tile once; shared-memory traffic raises memory words (2560 vs 768) and
  energy slightly (4300.8 vs 4157.4 pJ).
- `vecadd16_int16` verifies the vector-add kernel (load/stage/barrier/store).
- Energy = VSE DEFAULT dynamic model (`1.0 pJ/MAC + 0.005 pJ/SRAM-bit`).
  Area = VSE `estimate_area` on a minimal chip proxy (MAC units + SRAM + NoC;
  `sram_bytes` 16 for NPU4, 32 for GPU4/GPU8); programmable control-logic area
  is not modeled, so NPU4/GPU4 same-throughput rows tie by construction.
  Full data in `benchmarks/results/vse_xpu_compare.json`.

## Phase 3 cleanup: thread blocks + full VSE breakdown (2026-12-29)

- **Thread-block grid launch**: `gpu4_set_thread_blocks(gpu, 1..4)` (default 1)
  partitions tiled-matmul output tiles or vecadd elements across grid blocks;
  blocks execute sequentially in waves on the single SIMT engine, one barrier
  per block. `Gpu4KernelStats` gains `thread_blocks`, `block_waves`,
  `block_dim`. 4 blocks on 8×8 tiled keeps 120 cycles / 8 barriers; 2 blocks
  on vecadd16 uses 18 cycles / 2 barriers (extra block barrier). WASM API:
  `ohl_gpu4_set_thread_blocks`/`thread_blocks` (+ lane/shared peek).
- **Full VSE breakdown**: `benchmarks/vse_xpu_compare.py` now consumes every
  `benchmarks/results/*.json` row (including `cpu16_sw` and `npu4_rtl`) via
  VSE `estimate_power` + `estimate_area`, emitting compute/memory energy,
  compute/SRAM/NoC area, and modeled 1 GHz power/static/thermal fields
  (`schema ohl_vse_xpu_compare/2`). Key rows:

| XPU | Workload | E_pJ (comp+mem) | Area_mm2 (comp/sram/noc) |
|---|---|---:|---|
| gpu4 | matmul16x16_int4_tiled | 4300.8 (4096.0+204.8) | 0.079215 (0.016/1.3e-05/0.05) |
| gpu8 | matmul16x16_int4_tiled | 4300.8 (4096.0+204.8) | 0.098415 (0.032/1.3e-05/0.05) |
| gpu4 | vecadd16_int16 | 9.0 (0.0+9.0) | 0.079215 (0.016/1.3e-05/0.05) |
| npu4 | matmul4x4_batch64 | 4157.4 (4096.0+61.4) | 0.079208 (0.016/6e-06/0.05) |
| cpu16_sw | matmul4x4_int4 | 65.9 (64.0+1.9) | — (no chip proxy) |

- Power/thermal fields use a modeled 1 GHz clock only for watts; energy and
  cycles remain the primary metrics and wall-clock stays separate in JSON.
  Area caveat unchanged (control logic not modeled).

## TSU p-bit sampler + stochastic matmul mapping (2026-12-29)

`tsu/tsu_pbits.{h,c}` is an 8-p-bit seeded Ising/Boltzmann unit; benchmark
rows use the same `xpu_bench`/`bench_report.py` contract:

| XPU | Workload | Cycles | MACs | Mem_W | E_pJ (proxy) | Note |
|---|---|---:|---:|---:|---:|---|
| tsu | boltzmann8_anneal64 | 82 | 0 | 18 | 1.4 | 18 load + 64 sweeps; J=+1 ground state 0xFF, energy -32 |
| tsu | matmul4x4_int4_stochastic | 4080 | 64 | 24 | 65.9 | declared approximate stochastic mapping (255 sweeps), not exact GEMM |

- Native Boltzmann/annealing: 8 p-bits, 8×8 INT4 J + 8 INT4 h loaded via
  XPU bus, fixed-point sigmoid updates with seeded xorshift32; anneal beta_q4
  4→64 reaches ground state energy −32 (updates=512).
- Declared stochastic matmul mapping: bipolar p-bit bitstreams for each
  `A[i][k]`/`B[k][j]` pair (`P(+1)=(val+8)/16`), accumulate
  `E[s_a*s_b]` over 255 sweeps per output element and rescale by 64. Clearly
  labeled approximate (mean abs error ~7.12, max ~16 vs canonical C) — not a
  dense GEMM replacement; cycles/memory show why p-bit TSU is a sampler
  co-processor.
- VSE proxy caveat: `vse_xpu_compare.py` has no p-bit area model; TSU energy
  is a memory-only VSE proxy and `area_mm2` is null. Add TSU to the unified
  CPU16 XPU circuit (`cpu16_xpus`) with sidebar TSU tab + terminal commands.

## Tiny transformer end-to-end + VSE calibration (2026-12-30)

`experiments/tiny_transformer_bench.c` measures the fixed tiny model
(`D=16,H=4,HD=4,I=32,L=2,seq=8,vocab=32`) on the SRAM/DMA/NPU path;
`benchmarks/tiny_transformer_hw_compare.py` compares to `tiny_transformer_vse.py`
and writes `benchmarks/tiny_transformer_hw_calibration.json`. Logits checksum
`3233332867` matches the C golden reference.

| Mode | Metric | VSE baseline | OHL hardware | Ratio |
| --- | --- | ---: | ---: | ---: |
| prefill | cycles | 11,840 | 9,888 | 0.835 |
| prefill | MACs | 45,568 | 43,264 | 0.949 |
| prefill | memory bytes | 13,568 | 28,160 | 2.075 |
| prefill | energy (uJ) | 0.291348 | 0.269558 | 0.925 |
| decode | cycles (incl. weight DMA) | 2,096 | 2,688 | 1.282 |
| decode | MACs | 5,632 | 5,632 | 1.000 |
| decode | memory bytes | 7,008 | 13,664 | 1.950 |
| decode | energy (uJ) | 0.123415 | 0.231325 | 1.874 |
| decode_resident | cycles | 2,096 | 2,336 | 1.115 |
| decode_resident | energy (uJ) | 0.123415 | 0.006045 | 0.049 |
| both | area (mm2) | 0.066766 | 0.066766 | 1.000 |

- Energy/area use VSE DEFAULT 7nm `estimate_power`/`estimate_area`; DMA is
  modeled as HBM traffic, GEMM tile + SRAM words as SRAM traffic. Area tie is
  expected (same 4PE/4KiB proxy; programmable control logic not modeled).
- Calibration factors: prefill cycles 0.8351 / memory 2.0755 / energy 0.9252 /
  MACs 0.9494; decode cycles 1.2824 / memory 1.9498 / energy 1.8744 / MACs
  1.0; decode_resident cycles 1.1145 / energy 0.049.
- Traffic optimization pass 2: full K-slice staging (B-tile reuse across M,
  A-tile reuse across N, one barrier per K slice), 4-bank parallel DMA bursts
  (`1,408 DMA words -> 352 cycles`), batched token prefill (`M=seq`) and local
  K/V attention. Prefill `92,800 -> 30,720 -> 28,160` bytes and
  `26,240 -> 12,544 -> 9,888` cycles; decode token `3,104 -> 2,592 -> 2,336`.
- Prefill MAC gap is causal attention + softmax bookkeeping (OHL `43,264`,
  VSE full S×S `45,568`); decode MACs match `5,632` exactly.
- Weight residency insight: after one 2,816-byte DMA load into 4 KiB SRAM,
  decode token cycles drop `2,688 -> 2,336` and energy drops `0.231325 ->
  0.006045 uJ` (VSE streams weights from HBM each token).

### GPU4 GEMM-only comparator (2026-12-30)

`gpu4_tiled_gemm` (GPU4 arbitrary `M×N×K`, 4×4 tiles, 4/8 lanes, 1–4 thread
blocks) runs the same 14 batched tiny-transformer GEMM shapes/weights as the
NPU path (`M=8`, QKV/O `16×16`, gate/up `16→32`, down `32→16`, 40,960 MACs).
Every config matches the C reference (`checksum 2391892050`). This is
**GEMM-only**: no SRAM/DMA, attention, or fused ReGLU is included on GPU4.

| GPU4 config | Cycles | vs NPU GEMM (9,536) | Words | vs NPU GEMM (6,912) | Energy (uJ) | Area (mm2) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 4-lane / 1 block | 8,896 | 0.933 | 7,424 | 1.074 | 0.041554 | 0.079215 |
| 4-lane / 4 blocks | 8,896 | 0.933 | 7,424 | 1.074 | 0.041554 | 0.079215 |
| 8-lane / 1 block | 7,328 | 0.768 | 7,424 | 1.074 | 0.041554 | 0.098415 |
| 8-lane / 4 blocks | 7,328 | 0.768 | 7,424 | 1.074 | 0.041554 | 0.098415 |

- GPU4 GEMM is ~7–23% faster in cycles than the optimized NPU GEMM slice,
  with 7% more words; thread blocks 1 vs 4 do not change cycles (single SIMT
  engine sequential waves); 8 lanes cut compute/store cycles at higher area.
- GPU4 energy/area use the VSE GPU proxy (`num_pes=lanes`, `macs_per_pe=4`,
  32 B SRAM); memory is `gemm_words*2` SRAM traffic. Full results in
  `benchmarks/tiny_transformer_hw_calibration.json` under `gpu4_comparator`.

### GPU4 full transformer engine evaluation (2026-12-30)

`tiny_transformer_gpu_prefill[_cfg]` now runs the same SRAM/DMA/fused
ReGLU/attention pipeline with GPU4 tiled GEMMs; tests verify golden logits and
full trace (`tests/test_tiny_gpu_hw.c`). Prefill (`seq=8`) and decode token:

| GPU4 config | Prefill cycles | vs NPU 9,888 | Memory B | Energy uJ | Decode token cyc | Area mm2 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 4-lane / 1 block | 8,992 | 0.909 | 29,184 | 0.269599 | 2,280 | 0.081166 |
| 4-lane / 4 blocks | 8,992 | 0.909 | 29,184 | 0.269599 | 2,280 | 0.081166 |
| 8-lane / 1 block | 8,704 | 0.880 | 29,184 | 0.269599 | 2,280 | 0.100366 |
| 8-lane / 4 blocks | 8,704 | 0.880 | 29,184 | 0.269599 | 2,280 | 0.100366 |

- NPU full reference: prefill `9,888` cycles / `28,160` B; decode token
  `2,336` cycles; area `0.066766 mm²`. GPU4 full is 9–12% faster prefill and
  2.4% faster decode token, with 3.6% more memory and 22–50% more area
  (`0.081166`/`0.100366 mm²`).
- Engine decision: keep **NPU4 as default** engine (area, memory, guest/CPU
  integration), keep GPU4 full-layer backend available for latency-first
  evaluation via `tiny_transformer_gpu_prefill`; 8-lane GPU4 is best raw
  throughput if area is relaxed.
