# Handoff — Hardware Sim Lab (OHL + basics-OS + VSE plan)

Fresh-session entry point. Read this first, then `README.md`, `roadmap.md`,
`XPU_BENCHMARK_PLAN.md`, and `usage.md` in this folder.

## 1. Where the code lives

| Path | Role |
| --- | --- |
| `/home/manigupt/Hello/hardware_sim_lab/` | Main working repo (git initialized, no commits yet; most files untracked) |
| `/home/manigupt/Hello/hardware_sim_lab/basics-OS/` | Reference 16-bit VM + assembler (own git, modular C11) |
| `/home/manigupt/Hello/hardware_sim_lab/virtual_silicon/` | Ported VSE engine (do **not** edit VSE docs; only consume its findings/RTL tooling) |
| `/home/manigupt/Hello/Agentic_Unit_PIE/codebase/frontend/ohl/` | Synced browser app (from `hardware_sim_lab/web/` via `make sync-pie`) |
| `/home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_core/server/ohl_routes.py` | Backend layout persistence (`/ohl/api/layouts/{demo}`) |
| `/home/manigupt/Hello/hardware_sim_lab/docs/hardware_lab/` | **Docs** (this folder) — moved here from PIE `system_devpt_reports/hardware_lab` |
| `/home/manigupt/Hello/Agentic_Unit_PIE/system_devpt_reports/agent_core/PATTERNS_TO_AVOID.md` | Generalized workflow/token pitfalls + next-agent checklist |

**PIE server:** user owns it on port 8001. **Do not restart or kill it unless the
user explicitly asks.** If asked: run from `/home/manigupt/Hello/Agentic_Unit_PIE`
with `/home/manigupt/miniconda3/envs/myenv/bin/python codebase/server.py`.

## 2. What is implemented (status at handoff)

### Software / OS (Stage 0–5)
- **OHL-16 ISA** (`documentation/isa.md` mirrored here as `isa.md`): 11 base
  opcodes `[15:12] opcode | [11:8] reg | [7:0] imm`, 4×16-bit `R0..R3`,
  256×16 RAM, 8-bit immediates only, no `LOAD_MEM`/`STORE_MEM`, no
  register-register ALU, no shifts/bitwise opcodes.
- **Guest OS in assembly** (`basics-OS/kernel.asm` 4 words +
  `basics-OS/guest_os.asm` 254 words; `os_strings.h` packed 2 chars/word in
  disk blocks 4–11; boot sector word 127 = SHELL entry offset 75):
  lowercase-only shell `help / ls / cat / run / matmul / gpumatmul / fpga / tiny / exit`
  with `Unknown command`, `Usage: ...`, `File not found: PROG/TXT`,
  `NPU4 not present`, `GPU4 not present`; `fpga` runs TRAP 28 and prints
  `FPGA result: <decimal>` on SCREEN16; `tiny` runs TRAP 29 and prints
  `TINY ACCEL OK`/`OUT:` on SCREEN16.
- **BIOS primitives** (`basics-OS/traps/traps.c` in VM, `cpu/cpu16.c` in OHL):
  TRAP 0,1,2,3,7,8..22,27,28,29,30 (char I/O, guest CALL/RET, guest OS load from
  disk blocks 12–13, string streaming, disk word read, file exec, XPU
  load/exec/read, mode select, tiny accelerator demo, header/row formatting).
- **CPU16** (`cpu/cpu16.{h,c}`): FETCH/DECODE/EXEC, microcoded MUL/DIV,
  102 inputs / 119 outputs (char + NPU + GPU + FPGA + TSU + QPU buses), TRAP
  vector table `0xFF00 + code*2`, `cpu16_set_xpu_mask()` for per-XPU power
  gating; owns a `TinyAccel` descriptor/status path (`cpu16_tiny_*`).
- **SCREEN16** (`memory/screen.{h,c}`): character display driven by CPU16
  `out[0..15]` + `out[18]` strobe and console stream; bezel ⏻ power switch,
  blinking prompt cursor, scrollable wheel, soft keyboard + physical keyboard.
- **Browser** (`web/`): Logisim-style grid editor (10-unit grid, even vertical
  port distribution, ANSI gates, orthogonal user-clicked wires, signal colors),
  hierarchy drill-down (CPU16 → ALU16 → … → 5 NAND gates), Memory tab (RAM/disk
  hex viewer, boot cycle trace, Load disk.img), backend layout persistence.

### XPUs & FPGA RTL (M4 / Phase 2 / Phase 2b first step)
- **NPU4** (`npu/npu4.{h,c}`, kind 25): 2×2 INT4 PE tile array, 4×4 signed
  INT4 matmul (4 nibbles/16-bit word), 4 PE-array compute cycles (17 total
  cycles incl. 8 loads + exec + 4 reads), 35-wire CPU bus. Tiled GEMM
  (`npu4_tiled_matmul`) handles arbitrary M×N×K (1..64), INT8×INT4,
  4×4 tiles, int32 K-accumulation, packed row loads/stores, and
  `Npu4GemmStats`; tests in `tests/test_npu_tiled.c`.
- **Tiny accelerator tile path** (`memory/sram_tiles.{h,c}`,
  `llm/tiny_accel.{h,c}`): banked 4×512-word SRAM (4 KiB, bank-interleaved),
  DMA word loader from shared memory/disk, NPU4 tiled GEMM backend, fused
  ReLU/ReGLU requantization, double-buffer overlap accounting, CPU16
  descriptor/status APIs (`cpu16_tiny_*`), BIOS TRAP 29 and guest `tiny`
  command printing `TINY ACCEL OK` + `OUT: 11 15 13 11` to SCREEN16. Full
  layer-by-layer hardware execution (`llm/tiny_transformer_hw.{h,c}`) loads
  all weights via DMA into SRAM, runs NPU GEMM projections + fused ReGLU MLP
  + SRAM KV attention, matches golden logits/trace exactly (tests
  `tests/test_tiny_hw.c`), and prints `TINY LAYER OK`, `L0/L1 OUT`,
  `ARGMAX: 6 1196` on SCREEN16. End-to-end benchmark:
  `experiments/tiny_transformer_bench.c` +
  `benchmarks/tiny_transformer_hw_compare.py` write
  `benchmarks/tiny_transformer_hw_calibration.json` (after traffic pass 2:
  prefill 9,888 cycles vs VSE 11,840; weight-resident decode 2,336 cycles /
  0.006045 uJ). Traffic passes add batched token prefill, full K-slice A/B
  tile reuse, 4-bank DMA bursts (1,408 words → 352 cycles), single-read unpack
  and local K/V attention reuse. GPU4 full engine (`tiny_transformer_gpu_prefill`,
  `tests/test_tiny_gpu_hw.c`) matches golden: prefill 8,992/8,704 cycles,
  decode token 2,280, memory 29,184 B, area 0.081166/0.100366 mm²; NPU4 stays
  default (memory/area/CPU path), GPU4 kept for latency-first.
- **GPU4** (`gpu/gpu4.{h,c}`, kind 26): 4/8-lane configurable INT4 SIMT,
  4 SIMT cycles (17 total incl. bus) per 4×4 matmul, separate 35-wire CPU bus;
  Phase 3 shared/global memory + barrier + tiled 8×8/16×16 matmul/vecadd APIs,
  thread-block grid launch (`gpu4_set_thread_blocks`, 1–4 blocks, wave stats)
  and full VSE energy/area breakdown (`benchmarks/vse_xpu_compare.py`).
  Added `gpu4_tiled_gemm` arbitrary `M×N×K` comparator (int8×int4 → int32,
  4×4 tiles, 4/8 lanes, 1–4 blocks; `tests/test_gpu_gemm.c`). Tiny-transformer
  GPU4 GEMM-only rows (`8,896/7,328` cycles vs NPU GEMM `9,536`) and full GPU4
  engine rows (`tiny_transformer_gpu_prefill`: prefill `8,992/8,704` vs NPU
  `9,888`, decode token `2,280` vs `2,336`) are in
  `tiny_transformer_hw_calibration.json`; NPU4 remains the default engine.
- **FABRIC** (`fpga/fpga_fabric.{h,c}`, kind 43): programmable 8-LUT4 +
  8-FDCE fabric block with node routing (8 inputs/outputs, LUT/FF/const
  nodes), reprogrammable as full adder, 2-bit counter, etc.; sidebar Fabric
  tab presets + `fabric` terminal command + `fpga_fabric` demo.
- **CPU-attached FPGA** (`fpga/fpga_block.{h,c}`, kind 41): now a programmable
  fabric too — 4 LUT4 + 4 FDCE tiles, 1 BRAM16, 1 REG16, 2 PC16 pointers
  (write/read), 90 routing nodes; legacy XPU `load_w/load_a/exec/read` kept,
  programmable presets in FPGA tab and `ohl_fpga_*` fabric APIs added.
- **TSU** (`tsu/tsu_pbits.{h,c}`, kind 42): 8-p-bit seeded Ising/Boltzmann
  sampler, 8×8 INT4 couplings + 8 biases, fixed-point annealing, declared
  approximate stochastic matmul mapping, 4th CPU16 XPU bus (`out[79..98]`,
  `in[68..84]`, mask bit 3); sidebar TSU tab + `tsu` terminal commands.
- **Unified demo `cpu16_xpus`**: CPU16 + SCREEN16 + NPU4 + GPU4 + FPGA + TSU + QPU,
  202 wires, 7 components; each block has its own bezel ⏻ power switch (SCREEN
  boots system; NPU/GPU/FPGA/TSU/QPU are mutually exclusive in the UI — exactly one
  XPU on at a time toggles the single-bit effective CPU16 `xpu_mask`). Starts
  powered off.
- **SystemVerilog draft** (`rtl/npu4_pe.sv`, `rtl/npu4.sv`, `rtl/tb_npu4.sv`,
  `rtl/sim_npu4.py`, `rtl/check_sv.py`): synthesizable NPU4 PE/top + testbench
  replaying canonical goldens. **Project uses its own dependency-free SV
  structural/behavioral checker** (`rtl/check_sv.py`, `rtl/sim_npu4.py`);
  no external HDL simulator is required.
- **Benchmark contract** (`benchmarks/matmul4x4.h`, `experiments/xpu_bench.c`,
  `benchmarks/bench_report.py`, `benchmarks/BENCHMARK_RESULTS.md`,
  `tests/diff_vm_ohl.sh`): canonical 4×4 INT4
  A/B/C + batch8/64 tile workloads, unified table of simulated cycles
  (load/exec/compute/read), MACs, memory, VSE-calibrated energy, wall-clock
  (separate), 8 VM-vs-OHL differential cases.
- **Harness efficiency tools** (`Agentic_Unit_PIE/codebase/agent_core/tools/workflow_ops.py`):
  `build_verify` (derived-artifact DAG via `.artifacts.json`), `browser_session`
  (persistent owned CDP), `sanitizer_gate` (ASan/UBSan); pre/mid-chat hooks
  extended in `.opencode/plugins/{session-digest,tool-guard}/index.ts`.

## 3. Current verification baseline
Run from `/home/manigupt/Hello/hardware_sim_lab`:
```bash
make check               # 1784 checks, 0 failures; ASan/UBSan clean
./tests/os_golden.sh     # 9 checks + 8 differential cases OK
make wasm && make sync-pie
python3 rtl/check_sv.py && python3 rtl/sim_npu4.py && python3 benchmarks/bench_report.py
```
Golden transcript `tests/golden/os_session.txt` matches byte-for-byte on both
`basics-OS/vm` and OHL CPU16. Benchmark snapshot (canonical 4×4 INT4 matmul,
`benchmarks/BENCHMARK_RESULTS.md`): `cpu16_sw 344`, `npu4 17`, `npu4_rtl 17`,
`gpu4 17` simulated cycles (64 MACs; load/exec/compute/read breakdown in table;
VSE-calibrated energy; wall-clock separate).

## 4. Hard constraints & gotchas
1. **Guest OS code limit: 256 words** (RAM 0..255, 8-bit PC). Currently 256
   words — **zero headroom; compact before adding anything**. Check `./build/assembler` output after
   every `guest_os.asm` edit. Do not add features without compacting first.
2. **8-bit immediates**: cannot `LOAD R2, 1920`; BIOS traps take block+offset
   (`R1=block, R2=offset`). No `MOV` between registers — design boot args
   around registers that already hold values.
3. **EOF handling**: `TRAP 9` returns `0` at EOF; every shell/parse loop must
   treat `0` like newline, otherwise the VM hangs forever.
4. **Derived artifacts**: always run `python3 scripts/gen_derived.py` after
   `basics-OS/disk.img` changes, then `touch cpu/cpu16.c && make`, then
   `make wasm && make sync-pie`. Makefile lacks header dependency tracking —
   never assume `make` rebuilds on `.h` changes. Use `pie.build_verify`.
5. **Regenerate goldens** (`disk_words.txt`, `stage1_demo.txt`,
   `stage3_demo.txt`) when guest code/layout changes; `os_session.txt` must
   stay byte-identical.
6. **Docs live in** `hardware_sim_lab/docs/hardware_lab/` — update
   (`README.md`, `usage.md`, `isa.md`, `roadmap.md`) there (no longer mirrored to PIE).
7. **Do not edit `virtual_silicon` docs.** VSE is the design-space/area/power
   oracle, not a fifth XPU.
8. Use `pie.browser_session` for UI checks, never ad-hoc CDP scripts or
   fire-and-forget servers; never kill port 8001 (user-owned).

## 5. Next steps (per `XPU_BENCHMARK_PLAN.md`)
1. **Phase 2b (primary): FPGA/SystemVerilog** — own dependency-free checker
   path (`rtl/check_sv.py`, `rtl/sim_npu4.py`; no external HDL simulator
   required), add `rtl/cpu16.sv`, synthesize CPU16 + NPU4 on an FPGA board
   when available, HIL diff vs OHL + VSE area/timing estimates.
2. **Phase 3 (GPU4) — core + cleanup done** (shared/global memory, thread
   blocks, barrier, tiling, vecadd, full VSE energy/area breakdown); optional
   follow-ups: browser lane-state/shared-memory heatmap/kernel trace UI,
   richer SIMT warp scheduling.
3. **Phase 4 (p-bits TSU) — DONE**: `tsu/tsu_pbits.{h,c}` seeded 8-p-bit
   Ising/Boltzmann unit, native anneal + declared stochastic matmul benchmark,
   fourth CPU16 XPU bus, unified `cpu16_xpus` circuit + sidebar TSU tab/terminal.
4. **Phase 5** — FP4 E2M1, fused activation, banked SRAM tiles + DMA,
   `LOAD_MEM`/`STORE_MEM` guest ISA for arbitrary-dimension matmul; calibrate
   VSE with measured cycles/FPGA resources; mini SoC + VSE physics gate.

## 6. Patterns to avoid
See `system_devpt_reports/agent_core/PATTERNS_TO_AVOID.md` (browser CDP
boilerplate, stale derived artifacts, printf debugging, verbose build logs,
full-file re-reads, phantom golden diffs, duplicated docs, unmanaged servers).
Key harness tools: `pie.build_verify`, `pie.browser_session`,
`pie.sanitizer_gate`, `pie.file_diff`, `pie.md_outline`, `pie.symbol_body`.
