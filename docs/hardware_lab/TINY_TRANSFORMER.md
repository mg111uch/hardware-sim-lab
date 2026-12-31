# Tiny Transformer — OHL LLM Path

First priority is a **fixed tiny decoder-only transformer contract**, not more
wiring. VSE is the design-time oracle; the C/hardware stages must match its
numbers or explain the gap.

## Contract

- `D=16`, `H=4`, `head_dim=4`, `I=32`, `L=2`, `seq=8`, `vocab=32`, gated MLP
- Precision: weights INT4, activations INT8, KV INT8; no biases
- VSE transformer core: 5,120 params, 2,560 weight bytes (embedding/LM head
  excluded by VSE); full golden model with tied `vocab=32` embedding/LM head:
  5,632 params, 2,816 bytes
- All dims are multiples of the NPU4 4x4 tile; `head_dim=4` fits one tile/head
- One decode step: token lookup -> 2 x (RMSNorm -> QKV -> causal attention ->
  output projection -> residual -> RMSNorm -> gated MLP -> residual) ->
  final RMSNorm -> tied LM head logits

## Golden arithmetic contract (Step 1 — implemented)

Reference: `llm/tiny_ops.{h,c}` + `llm/tiny_transformer.{h,c}`; CLI export:
`build/tiny_transformer_ref`; deterministic golden:
`tests/golden/tiny_transformer.json`.

- INT4 weights in `[-8,7]`; INT8 activations/KV in `[-128,127]`
- Token embedding: INT4 value shifted left 4 into INT8 (`[-128,112]`)
- RMSNorm (parameter-free): `round(x*64 / max(1, isqrt(mean(x^2))))`
- Linear/MLP/LM head: int32 accumulation, requantize round-half-away `>> 6`,
  saturate to INT8
- Gated MLP (ReGLU): `sat8(round(relu(gate)*up / 128))`
- Attention logits: `round(q·k >> 11)`; softmax LUT `exp(-d/4)` (d clamped
  0..31, max subtracted); context = weighted value average
- Causal KV cache is INT8; incremental decode matches prefill exactly
- Deterministic seed `0x13579BDF`; fixed tokens `{1,5,3,7,2,0,4,6}`;
  all-8 logits FNV-1a32 checksum = `3233332867`

## VSE baseline (OHL proxy)

Proxy: 4 PE x 1 MAC/cycle, 1 GHz, 2 B/cycle (16-bit), 4 KiB SRAM, 1 bank,
4-deep buffering, 7 nm VSE dynamic model.

| Mode | Tokens | Cycles | MACs | Memory | Compute util | Memory util | Energy (uJ) | Bound |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| decode | 1 | 2,096 | 5,632 | 7,008 B | 67.2% | 33.2% | 0.123415 | memory |
| prefill | 8 | 11,840 | 45,568 | 13,568 B | 96.2% | 10.3% | 0.291348 | compute |

Reproduce: `conda run -n myenv python benchmarks/tiny_transformer_vse.py`
(add `--json` for machine-readable output).

## NPU4 tiled GEMM (Step 2 — implemented)

`npu/npu4.{h,c}` adds `npu4_tiled_matmul(npu, A, B, m, n, k, C, &stats)`:

- `C[m*n] = A[m*k] (INT8) x B[k*n] (INT4 in [-8,7])`, row-major
- 4x4 output-stationary tiles in row-major tile order, int32 accumulation
  across arbitrary `k` (partial tiles zero-padded); dims `1..64`
- Packed row path: A rows = 2 INT8/word, B rows = 4 INT4/word (nibble low
  first), C int32 stores = 2 words/value
- `Npu4GemmStats` reports tiles, MACs, cycles (`load + barrier + compute +
  store`), global/shared word counts and barrier count; stored pointer via
  `npu4_gemm_stats()`
- `npu4_pack_i4_row` / `npu4_unpack_i4_row` expose the packed INT4 row format
- Reference tests: `tests/test_npu_tiled.c` (partial tiles, rectangular K
  accumulation, exact cycle formulas, validation errors)

## SRAM tiles + DMA + fused activation (Step 3 — implemented)

`memory/sram_tiles.{h,c}` and `llm/tiny_accel.{h,c}` add:

- 4-bank × 512-word 16-bit SRAM (4 KiB), bank-interleaved word addressing
- DMA word loader from shared memory (`tiny_accel_dma_load`) and disk image
  words (`tiny_accel_dma_disk_load`), packet/word cycle accounting
- `TinyAccelDesc`: LINEAR (`A[m×k] INT8 × W[k×n] INT4`, optional fused ReLU)
  or fused `MLP_REGLU` (gate+up → ReGLU hidden in scratch → down, no hidden
  SRAM round-trip), int8 packed 2/word, int4 packed 4/word
- `TinyAccelStats`: DMA words/cycles, GEMM load/compute cycles, fusion cycles,
  modeled double-buffer overlap `min(load, compute)`, total cycles and MACs
- CPU16 descriptor/status path (`cpu16_tiny_*`) plus BIOS TRAP 29 and guest
  shell command `tiny`; the demo runs a fused `1×4×8` ReGLU MLP and prints
  `TINY ACCEL OK ...` + `OUT: 11 15 13 11` to the CPU console / SCREEN16
- Tests: `tests/test_tiny_accel.c` (SRAM banks, DMA, pack/unpack, linear/MLP
  references, overlap cycle formula, descriptor validation, screen output)

## Layer-by-layer hardware execution (Step 4 — implemented)

`llm/tiny_transformer_hw.{h,c}` runs the full fixed model through `TinyAccel`:

- All model weights (embedding + 2 layers, 1408 packed INT4 words) are loaded
  by DMA into banked SRAM at fixed addresses; transposed projection weights
  are packed for the NPU tiled GEMM `[k×n]` convention.
- Batched prefill per layer: batch embedding/RMSNorm → batched Q/K/V LINEAR
  NPU GEMMs → causal INT8 attention with local K/V + SRAM KV-cache writes →
  batched output projection → residual → RMSNorm → batched fused ReGLU MLP →
  residual → final RMSNorm → tied-embedding int32 logits.
- Exact golden parity verified by `tests/test_tiny_hw.c`: all 8×32 logits and
  the complete last-token intermediate trace (`q/k/v`, `attn_ctx`, `attn_proj`,
  `resid1`, `gate/up/act`, `mlp_proj`, `out`, `final_norm`) match the C
  reference (`tiny_forward_prefill`) including shorter sequence `n=3`.
- Batched hardware cycle summary on the fixed prefill: DMA `1408`
  words/cycles, GEMM `11392` cycles, fusion `2304`, double-buffer overlap
  `2560`, total `12544` cycles, GEMM MACs `40960` (attention vector ops
  excluded from NPU MAC count); trace counts recorded in
  `TinyTransformerHwStats`.
- Guest `tiny` now also prints `TINY LAYER OK: L2 S8 ...`, `L0 OUT: -63 60
  -127 -76`, `L1 OUT: -62 59 -128 -73`, and `ARGMAX: 6 1196` to SCREEN16.

## End-to-end benchmark + VSE calibration (Step 5 — implemented)

- `experiments/tiny_transformer_bench.c` emits hardware JSON (batched prefill
  plus one-token decode slice with context-8 KV words; logits checksum verified
  `3233332867`).
- `benchmarks/tiny_transformer_hw_compare.py` runs the benchmark, applies VSE
  DEFAULT 7nm power/area (`DMA=HBM`, tile/SRAM=`SRAM`), prints the comparison
  table, and writes `benchmarks/tiny_transformer_hw_calibration.json`.

| Mode | Metric | VSE baseline | OHL hardware | Ratio |
| --- | --- | ---: | ---: | ---: |
| prefill | cycles | 11,840 | 9,888 | 0.835 |
| prefill | MACs | 45,568 | 43,264 | 0.949 |
| prefill | memory bytes | 13,568 | 28,160 | 2.075 |
| prefill | energy (uJ) | 0.291348 | 0.269558 | 0.925 |
| prefill | area (mm2) | 0.066766 | 0.066766 | 1.000 |
| decode | cycles (incl. weight DMA) | 2,096 | 2,688 | 1.282 |
| decode | MACs | 5,632 | 5,632 | 1.000 |
| decode | memory bytes | 7,008 | 13,664 | 1.950 |
| decode | energy (uJ) | 0.123415 | 0.231325 | 1.874 |
| decode_weight_resident | cycles | 2,096 | 2,336 | 1.115 |
| decode_weight_resident | energy (uJ) | 0.123415 | 0.006045 | 0.049 |

Calibration factors (multiply VSE prediction to match OHL activity):
prefill cycles `0.8351`, memory `2.0755`, energy `0.9252`, MACs `0.9494`;
decode cycles `1.2824`, memory `1.9498`, energy `1.8744`, MACs `1.0000`;
decode weight-resident cycles `1.1145`, energy `0.049`. Area factor `1.0`
(same 4PE/4KiB chip proxy; control logic not modeled).

Insights fed back to VSE:
- MAC difference prefill is causal attention + no softmax MAC bookkeeping
  (`43,264` vs VSE full S×S `45,568`); decode MACs match exactly (`5,632`).
- SRAM/tile traffic optimization passes cut prefill memory calibration
  `6.84× -> 2.075×` and cycles `2.216× -> 0.835×`; remaining word-level
  traffic is mostly SIMD-unfriendly pack/unpack and B-tile loads.
- Keeping 2,816-byte weights resident in the 4 KiB SRAM after one DMA load
  cuts decode energy by ~20× vs streaming them from HBM each token (and
  cuts decode cycles from 2,688 to 2,336), confirming weight residency.

## Traffic optimization (Step 6 — implemented)

- `npu4_tiled_matmul` full K-slice staging: each K slice loads all M rows of A
  and all N columns of B once, reuses A across N and B across M, has one
  barrier per K slice, and accumulates directly in caller int32 C.
- `tiny_accel_unpack_i8` reads each packed word once (2× fewer reads).
- `tiny_accel_dma_load` uses 4-bank parallel bursts (`1408` words in `352`
  cycles; SRAM sequential addresses hit banks 0–3 round-robin).
- `tiny_transformer_hw_prefill` batches all sequence tokens per layer
  (`M=seq`) so Q/K/V/output/MLP GEMMs reuse weights across tokens, reads K/V
  arrays locally for causal attention, and uses six 64-word batched SRAM
  working buffers.
- Prefill memory words dropped `46,400 -> 15,360 -> 14,080`
  (92,800 -> 30,720 -> 28,160 B); cycles dropped
  `26,240 -> 12,544 -> 9,888` (below VSE 11,840); decode token cycles
  `3,104 -> 2,592 -> 2,336` (2,688 incl. weight DMA). All golden logits and
  trace tests still pass exactly.

## GPU4 GEMM-only comparator (implemented)

- `gpu4_tiled_gemm` supports arbitrary `M×N×K` (1..64), 4×4 tiles, 4/8 lanes
  and 1–4 thread blocks with int8 A × int8/INT4 B -> int32 C; tests in
  `tests/test_gpu_gemm.c`.
- `experiments/tiny_transformer_bench.c` runs the same 14 batched tiny-model
  GEMM shapes/weights on GPU4 (4-lane / 8-lane × 1 / 4 blocks), verifies every
  output against C reference (checksum `2391892050`), and reports
  `gpu4_comparator` plus VSE energy/area.
- GEMM-only results vs optimized NPU GEMM slice (`9,536` cycles, `6,912` words,
  40,960 MACs): GPU4 4-lane `8,896` cycles (0.933×), 8-lane `7,328` cycles
  (0.768×), words `7,424` (1.074×), energy `0.041554 uJ`, area
  `0.079215`/`0.098415 mm²`.

## GPU4 full transformer engine evaluation (implemented)

- `TinyAccel` now has `NPU` and `GPU` backends (`tiny_accel_create_backend`,
  `tiny_accel_gpu_configure`); `tiny_transformer_gpu_prefill[_cfg]` runs the
  same SRAM/DMA/fused-ReGLU/attention pipeline on GPU4 GEMMs, matching golden
  logits/trace exactly (`tests/test_tiny_gpu_hw.c`).
- Results (`4-lane/8-lane`): prefill `8,992`/`8,704` cycles (0.909×/0.880×
  NPU `9,888`), memory `29,184 B` (vs NPU `28,160`), energy `0.269599 uJ`,
  area `0.081166`/`0.100366 mm²`; decode token `2,280` cycles (0.976× NPU
  `2,336`); thread blocks 1 vs 4 unchanged in the single-engine model.
- Decision: keep **NPU4 as default** (better memory/area and guest/CPU path);
  retain GPU4 full backend for latency-first evaluation; 8-lane GPU4 is the
  raw cycle winner if area is relaxed.

## Implementation order

1. VSE baseline contract — done; C golden reference, vectors and JSON export —
   done (`make check` diffs the golden export).
2. NPU4 tiled GEMM with K-accumulation and arbitrary dims — done.
3. SRAM tiles + DMA + fused activation path — done.
4. Layer-by-layer transformer execution against golden vectors — done.
5. End-to-end benchmark and VSE calibration feedback — done.
6. SRAM/tile traffic optimization — done (batched prefill, K-slice reuse,
   4-bank DMA bursts, packed-read unpack, attention K/V reuse).
7. GPU4 GEMM-only comparator — done (arbitrary GPU4 GEMM + benchmark rows).
8. GPU4 full transformer engine evaluation — done (`tiny_transformer_gpu_prefill`).
9. Optional offline tiny pretrained checkpoint export.
