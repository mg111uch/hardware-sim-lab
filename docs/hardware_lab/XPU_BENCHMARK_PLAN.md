# Multi-XPU Plan — FPGA RTL, Small GPU, p-bit TSU, Benchmarks & VSE

Goal: take the working OHL-16 CPU + INT4 NPU4 simulator into real HDL/FPGA
and a measured, apples-to-apples comparison of **four XPUs** on matrix work,
with `virtual_silicon` (VSE) as the design-space / power / area oracle.

## Guiding decisions

1. **Benchmark contract first.** Freeze one canonical 4×4 signed INT4 workload
   (`A × B = C`, from `disk.img` block 15) and one metric schema before
   implementing more XPUs. Report simulated cycles, instructions/MACs,
   memory/disk accesses and estimated energy **separately from wall-clock**.
2. **Native workloads + declared cross-XPU mapping.** CPU16, NPU4 and GPU4 run
   INT4 matmul natively. A p-bit TSU is a stochastic/Ising sampler, not a dense
   GEMM engine: benchmark it natively (Boltzmann/annealing) *and* include a
   clearly labeled stochastic/Ising matmul mapping in the cross-XPU table.
3. **CPU16 needs a defined software matmul path** (`LOAD_MEM`/`STORE_MEM`
   extension, Phase 4) to be comparable; until then its row is the software
   reference VM loop, explicitly labeled.
4. **VSE is the oracle above the four XPUs, not a fifth XPU.** Feed measured
   OHL cycles and FPGA LUT/BRAM/DSP/clock into `virtual_silicon` to calibrate
   its analytical cost models; use `vse/fpga`, `vse/rtl.py`,
   `vse/asic/physical.py` for RTL generation, timing closure, and area/power
   estimates; honor its physics gate (algorithmic vs physical savings).
5. **Staged parallelism, not 4-way churn.** One C core stays the golden
   reference; separate directories (`benchmarks/`, `rtl/`, `gpu/`, `tsu/`) and
   `.artifacts.json` nodes prevent drift.

## Phases

| Phase | Track | Deliverable & checkpoint |
| --- | --- | --- |
| **0** | Benchmark contract | `benchmarks/matmul4x4.h` (canonical INT4 A, B, C), `benchmarks/bench_report.py` (unified table: cycles, MACs, memory accesses, estimated energy, wall-clock separately), `experiments/xpu_bench.c` |
| **1** | **FPGA/SystemVerilog (primary, Phase 2b)** | Synthesizable `rtl/npu4_pe.sv`, `rtl/npu4.sv` + `tb_npu4.sv` replaying OHL's golden 4×4 INT4 matmul; then `rtl/cpu16.sv`; synthesize on Arty A7 / DE10-Lite / Basys 3; hardware-in-the-loop diff vs OHL + VSE area/timing estimate |
| **2** | **Small SIMT GPU (OHL C sim)** | `gpu/gpu4.{h,c}`: 4 INT4 SIMT lanes, shared/global memory, matmul kernel; canonical workload; compare cycles/energy vs NPU4 to quantify fixed-vs-general thesis |
| **3** | **p-bits TSU** | `tsu/tsu_pbits.{h,c}`: seeded p-bit/Ising unit; native Boltzmann/annealing benchmark first, then declared stochastic-matmul mapping |
| **4** | **CPU16 + NPU upgrades** | FP4 E2M1, fused activation, banked SRAM tiles + DMA, `LOAD_MEM`/`STORE_MEM` for arbitrary-dimension matmul |
| **5** | **VSE integration + mini SoC** | Calibrate VSE cost models with measured cycles/FPGA resources; combine CPU16 + NPU4 + GPU4 + TSU on `Bus16`/`AddrDecoder16`; full benchmark matrix + VSE physics gate |

## Execution order
1. **Phase 0 + Phase 1 together** — small measurement contract + primary HDL
   learning goal with a crisp checkpoint (`4×4 INT4 matmul in SystemVerilog
   matches OHL golden, clean timing on FPGA once toolchain/board available`).
2. **Phase 2 (GPU4)** — reuses the frozen golden workload.
3. **Phase 3 (TSU)** — native sampling benchmark before cross-XPU matmul.
4. **Phase 4 → Phase 5** — wider precision/memory, then VSE calibration and
   the combined mini SoC.

## Scope notes
- `virtual_silicon` docs remain untouched; this plan only consumes its findings
  and RTL/ASIC tooling.
- Project policy uses its own dependency-free SV checker/behavioral simulator
  (`rtl/check_sv.py`, `rtl/sim_npu4.py`), not external HDL libraries; RTL is
  checked structurally and behaviorally against OHL goldens now. Board
  synthesis remains hardware-gated when a board/toolchain is available.
