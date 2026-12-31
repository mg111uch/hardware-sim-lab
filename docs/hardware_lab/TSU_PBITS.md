# TSU — 8-p-bit Ising / Boltzmann Sampler

## Hardware block (`tsu/tsu_pbits.{h,c}`, kind `TSU` = 42)

- 8 p-bits (`s_i ∈ {-1,+1}`, state mask bit i = +1), 8×8 signed INT4
  couplings `J[i][j]`, 8 signed INT4 biases `h[i]`, seeded xorshift32 PRNG
  (default seed `0x5EED1234`, deterministic by default).
- XPU-compatible bus (20 in / 17 out):
  - `in[0..15]` data word (4 packed signed INT4 nibbles)
  - `in[16]` `load_w`: next 4 coupling nibbles (16 words fill J row-major)
  - `in[17]` `load_a`: next 4 bias nibbles (2 words fill h)
  - `in[18]` `exec`: 8-sweep anneal, beta_q4 ramps 4 → 64
  - `in[19]` `read`: drives 8-bit spin mask to `out[0..7]`
  - `out[16]` done
- Clocked path updates one synchronous sweep per clock. C API also exposes
  `tsu_set_seed`, `tsu_run(tsu, sweeps, beta0_q4, beta1_q4, stats)`,
  `tsu_stochastic_matmul(...)`, `tsu_state`, `tsu_energy`, `tsu_clear`.
- Update model: local field `h_i + Σ_j J_ij s_j` → `f = field·beta_q4/16`
  clamped ±64; `|f|≥8` saturates deterministic, otherwise
  `p(+1) = 0.5 ± |f|/(2(|f|+2))`; draw a byte from the seeded PRNG.
  Ising energy: `−Σ h_i s_i − ½ Σ_i,j J_ij s_i s_j`.

## CPU16 attachment

- Fourth XPU bus: `out[79..94]` data, `out[95..98]` strobes
  (load_w/load_a/exec/read), `in[68..83]` result, `in[84]` done.
- `xpu_mask` bit 3 gates presence; BIOS `XPU_SET_MODE` (TRAP 27) value `3`
  selects TSU. Existing guest OS commands/transcript are unchanged.
- Unified `cpu16_xpus` demo: CPU16 + SCREEN16 + NPU4 + GPU4 + FPGA + TSU + QPU
  (7 components, 202 wires); NPU4/GPU4/FPGA/TSU/QPU have mutually exclusive ⏻
  power switches (only one XPU powered at a time).
- Browser sidebar **TSU** tab (seed, J=+1 preset, anneal, clear, state/energy)
  and `OHL> tsu [id] preset|seed|loadw|loada|run|state|energy|clear`.

## Benchmarks (see `benchmarks/BENCHMARK_RESULTS.md`)

| XPU | Workload | Cycles | MACs | Note |
|---|---|---:|---:|---|
| tsu | boltzmann8_anneal64 | 82 (18 load + 64 sweeps) | 0 | J=+1 ground state `0xFF`, energy −32 |
| tsu | matmul4x4_int4_stochastic | 4080 | 64 | declared approximate p-bit mapping; mean abs error ~7 vs canonical C |

VSE's dynamic/area proxy models MAC units + SRAM + NoC only; TSU rows have no
VSE p-bit area model and their energy in `vse_xpu_compare.json` is a
memory-only proxy (p-bit dynamics energy not calibrated). The stochastic
matmul row is explicitly a declared mapping, not an exact dense GEMM result.
