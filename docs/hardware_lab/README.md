# Hardware Sim Lab — Project README

A single, from-scratch laboratory for learning **computer architecture, operating
systems, and hardware simulation**. It has two connected halves:

- **Software (`basics-OS/`)** — a modular 16-bit virtual machine, assembler,
  virtual disk, file system, and guest OS written in C11.
- **Hardware (`core/`, `logic/`, `wasm/`, `web/`, `memory/`, `interconnect/`,
  `cpu/`, `demos/`)** — **OHL (Open Hardware Laboratory)**, a dependency-free C11
  digital logic simulator with a WebAssembly browser frontend that executes the
  same `basics-OS` disk image.

The governing idea from `Hardware_lab.md` is **simulator-first**: build the
simulation engine yourself, keep one C core as the single source of truth, use C
as the reference implementation for everything later built as circuits, and add
no third-party runtime libraries. See `roadmap.md` for the **future plan**.

## Implemented milestones (complete)

| Milestone | Deliverable | Status |
| --- | --- | --- |
| M0 — Foundation | Strict C11 build, Makefile, test harness, docs | Done |
| M1 — Digital logic engine | 4-state signals, NAND-derived gates, topological scheduler, clock, DFF/REG8, NAND-only 8-bit adder | Done (512 checks) |
| M2-FE — Browser frontend | Handle-based WASM API, plain-JS canvas editor, dashboard, waveform, hierarchy drill-down, backend layout persistence, `OHL>` REPL, PIE extension | Done |
| basics-OS modularization | `cpu/`, `memory/`, `filesystem/`, `traps/`, `shell/`, shared-header assembler; no behavior change | Done |
| Stage 0 — ISA contract | OHL-16 `isa.md`, golden disk word dump, golden OS transcript, `tests/os_golden.sh` | Done |
| Stage 1 — Memory, bus, disk | 256×16 RAM, `SIG_Z` 16-bit bus, address decoder, memory-mapped disk controller; `disk.img` boot sector + directory loaded | Done |
| Stage 2 — 16-bit ALU & registers | Hierarchical compound components (`HALF_ADDER`→`FULL_ADDER`→`ADDER8`→`ADDER16`→`ALU16`), `REG16`, `PC16`, `IR16`, `REGFILE4X16` | Done |
| Stage 3 — CPU control unit | `CPU16` (FETCH/DECODE/EXEC, all 11 opcodes, microcoded MUL/DIV, TRAP vector); boots `basics-OS/disk.img` with golden-matching transcript | Done |
| Stage 4 — Guest OS services | `kernel.asm` + `guest_os.asm` assembled into `disk.img`; shell, FS, command parsing and disk iteration run as guest OHL-16 instructions; VM + CPU16 share a small BIOS of MMIO/disk primitives | Done |
| Stage 5 — Integration & differential testing | Memory/disk hex viewer, boot cycle trace, `Load disk.img` button, automated VM-vs-OHL differential harness (`tests/diff_vm_ohl.sh`) | Done |
| M4a/b — INT4 NPU + guest matmul | `NPU4` 2×2 INT4 systolic MAC array beside CPU16, CPU-controlled via 35-wire bus + BIOS traps 18–22, guest `matmul` command prints `C = A×B` on SCREEN16 | Done |
| Phase 2 — INT4 GPU + unified XPU circuit | `GPU4` 4-lane INT4 SIMT engine, unified `cpu16_xpus` circuit (CPU16 + SCREEN16 + NPU4 + GPU4 + FPGA + TSU + QPU, 202 wires), five mutually exclusive XPU power buttons, guest `gpumatmul`, `benchmarks/bench_report.py`; programmable CPU-attached FPGA + standalone `FABRIC`; `TSU` Ising/Boltzmann sampler; 2-qubit `QPU` state-vector processor | Done |

### Stage 0 — shared ISA contract
- OHL-16 `documentation/isa.md` matches `basics-OS/cpu/cpu.h` (`Opcode`, `VM`,
  TRAP codes) and the OHL `CPU16` control unit. Instruction word:
  `[15:12] opcode | [11:8] reg | [7:0] imm`, 4 × 16-bit registers, 256 × 16-bit
  memory, 16 opcodes (0–10 plus extended guest BIOS traps).
- Golden vectors in `tests/golden/disk_words.txt` and
  `tests/golden/os_session.txt`, reproducible via `./tests/os_golden.sh`.

### Stage 1 — memory, bus, and disk
- `memory/memory.{h,c}`: 256×16 `Ram16`, memory-mapped `Disk16` controller
  (block, offset, data word, status), `system_load_disk_image()`.
- `interconnect/bus.{h,c}`: 16-bit `Bus16` with `SIG_Z` tri-state resolution and
  `SIG_X` contention detection, plus `AddrDecoder16`.
- Boot sector → RAM `0..127`, directory → RAM `128..140`; disk MMIO reads
  `PROG[0]=0x1005` and `TXT[0]=0x1048`.

### Stage 2 — 16-bit ALU and register file
- `core/compound.{h,c}` wraps internal subcircuits as reusable components with
  boundary BUF ports and optional custom clock. Hierarchy:
  NAND → `HALF_ADDER` (5 NANDs) → `FULL_ADDER` → `ADDER8` → `ADDER16` →
  `ALU16` (833 nested components; ADD, SUB, AND, OR, XOR, Z/C/N flags).
- `logic/reg16.{h,c}`: `REG16`, `IR16`, `PC16` (load/inc), `REGFILE4X16`.

### Stage 3 — CPU control unit
- `cpu/cpu16.{h,c}`: L3 `CPU16` owning `ALU16`, `REGFILE4X16`, `PC16`, `IR16`,
  `RAM16`, `BUS16`, `DEC16`; FETCH → DECODE → EXEC, all 11 base opcodes with
  microcoded MUL/DIV via ALU16, TRAP vector table at `0xFF00 + code*2`.

### Stage 4 — guest OS services (Stage 4 guest OS)
- `basics-OS/kernel.asm` (4 words) + `basics-OS/guest_os.asm` (254 words in disk
  blocks 12–13) + `basics-OS/os_strings.h` (packed 2 chars/word in blocks 4–11)
  are assembled into `disk.img` by a two-pass label-aware assembler; boot sector
  word 127 holds the guest `SHELL` entry offset (75).
- Lowercase-only shell (`help / ls / cat / run / matmul / gpumatmul / fpga / tiny / exit`) with full error
  handling (`Unknown command`, `Type help for available commands.`,
  `Usage: <cmd>`, `File not found: PROG/TXT`), directory iteration via
  `DISK_READ`, hex dump, file loading, and child execution — all guest OHL-16
  instructions. `basics-OS/traps/traps.c` and `cpu/cpu16.c` provide only a
  **BIOS** of device primitives (TRAP 0,1,2,3,7,8..15,16,17: display/keyboard,
  guest CALL/RET, guest OS load, string streaming, disk word read, file
  load + child exec, hex/decimal/char formatting). No C shell or FS remains.
- `cpu/os_disk_bytes.h` embeds the disk image for browser WASM;
  `memory/screen.{h,c}` provides `SCREEN16` wired to `CPU16` char/strobe
  outputs with a bezel power switch, blinking prompt cursor, and soft keyboard.

### M4 — INT4 NPU (`npu/npu4.{h,c}`)
- `NPU4` is a separate component placed beside `CPU16`: 2×2 PE tile array,
  4×4 signed INT4 matrices packed 4 nibbles per 16-bit word, 16-bit
  accumulators, 4 PE-array compute cycles per matmul (17 total incl. bus),
  `done` status, `[-8,7]` saturating output matching RTL.
- CPU16 controls it over a visible 35-wire bus (`out[19..34]` data,
  `out[35..38]` load_w/load_a/exec/read strobes, `in[17..32]` result bus,
  `in[33]` done) driven by BIOS traps 18–22; CPU prints results on `SCREEN16`.
- Guest `matmul` command in `guest_os.asm` loads demo matrices from disk block
  15, executes NPU matmul, and displays `C = A×B` as four signed rows.
- **Tiled GEMM** (`npu4_tiled_matmul`): arbitrary `M x N x K` (1..64) with
  4×4 output tiles, int32 K-accumulation, INT8 activations × INT4 weights,
  packed 16-bit row loads (2 INT8/word A, 4 INT4/word B), 2-word int32 stores,
  and `Npu4GemmStats` cycle/word/barrier breakdown; `npu4_gemm_stats()`,
  `npu4_pack_i4_row()`/`npu4_unpack_i4_row()` and
  `tests/test_npu_tiled.c` cover partial tiles and exact cycle formulas.
- The `cpu16_xpus` demo wires CPU16 + NPU4 + GPU4 + FPGA + SCREEN16; NPU4 verified
  against a C reference in `tests/test_npu.c` and the VM-vs-OHL differential harness.
  Running `matmul` on a circuit without NPU4 prints `NPU4 not present` (BIOS
  `NPU_EXEC` reports presence in `R1`).
- **Tiny accelerator tile path** (`memory/sram_tiles.{h,c}`,
  `llm/tiny_accel.{h,c}`): 4-bank × 512-word (4 KiB) SRAM with bank-interleaved
  addressing, DMA word loader from shared memory/disk, NPU4 tiled GEMM
  backend, fused ReLU / gated MLP ReGLU requantization, and double-buffer
  overlap cycle accounting (`TinyAccelDesc`, `TinyAccelStats`). CPU16 owns an
  accelerator instance with descriptor/status/SRAM/DMA APIs
  (`cpu16_tiny_*`) and BIOS TRAP 29 (`TINY_ACCEL_RUN`); guest shell command
  `tiny` runs the fused `1×4×8` ReGLU MLP demo (`OUT: 11 15 13 11`) and the
  full tiny transformer hardware path (`llm/tiny_transformer_hw.{h,c}`:
  weights DMA-resident in SRAM, NPU GEMMs, SRAM KV cache, exact golden logits
  and trace) printing `TINY ACCEL OK`, `TINY LAYER OK`, `L0/L1 OUT`, and
  `ARGMAX: 6 1196` to the CPU console / SCREEN16; `tests/test_tiny_hw.c`
  checks golden parity.
- **Tiny transformer end-to-end benchmark**: `experiments/tiny_transformer_bench.c`
  + `benchmarks/tiny_transformer_hw_compare.py` compare hardware prefill/decode
  cycles, MACs, memory, energy and area against `tiny_transformer_vse.py`;
  calibration factors are written to
  `benchmarks/tiny_transformer_hw_calibration.json` and summarized in
  `benchmarks/BENCHMARK_RESULTS.md` (after traffic pass 2: prefill cycles
  0.835× vs VSE, memory 2.075×; weight-resident decode 2,336 cycles /
  0.006045 uJ vs VSE 0.123415 uJ). Traffic passes add batched token prefill,
  full K-slice A/B tile reuse, 4-bank DMA bursts (1,408 words → 352 cycles),
  single-read unpack and local K/V attention reuse. Benchmark also emits GPU4
  GEMM-only (reference-checked `2391892050`) and GPU4 full-engine rows
  (`tiny_transformer_gpu_prefill`): 4/8-lane prefill 8,992/8,704 cycles vs
  NPU 9,888, decode token 2,280 vs 2,336; area 0.081166/0.100366 vs NPU
  0.066766 mm²; NPU remains default, GPU4 available for latency-first.

### Phase 2 — GPU4 and the unified XPU circuit
- `gpu/gpu4.{h,c}`: 4/8-lane configurable SIMT INT4 engine (4 SIMT compute
  cycles, 17 total incl. bus, for 4×4 matmul = 64 MACs at 4 lanes) on a
  separate CPU16 bus (`out[39..58]`, `in[34..50]`). Phase 3 adds shared/global
  memory, thread-block barrier/grid launch (`gpu4_set_thread_blocks`, 1–4
  blocks with wave stats), vector add, and true 8×8/16×16 tiled
  K-accumulation (`gpu4_tiled_matmul`, `gpu4_vector_add`, `Gpu4KernelStats`);
  full VSE energy/area breakdown in `benchmarks/vse_xpu_compare.py`.
  Added `gpu4_tiled_gemm` arbitrary `M×N×K` comparator (int8×int4 → int32,
  4×4 tiles, 4/8 lanes, 1–4 blocks; `tests/test_gpu_gemm.c`). Tiny-transformer
  GPU4 GEMM-only benchmark: 4-lane 8,896 cycles / 8-lane 7,328 cycles vs
  optimized NPU GEMM slice 9,536 (same 40,960 MACs; checksum `2391892050`),
  energy 0.041554 uJ, area 0.079215/0.098415 mm². Full GPU4 transformer engine
  (`tiny_transformer_gpu_prefill`, same SRAM/DMA/fusion/attention) matches
  golden logits/trace: prefill 8,992/8,704 cycles vs NPU 9,888; decode token
  2,280 vs 2,336; memory 29,184 vs 28,160 B; area 0.081166/0.100366 mm²;
  `tests/test_tiny_gpu_hw.c`. Engine decision: NPU4 stays default.
- **Unified `cpu16_xpus` demo** is the only OHL system circuit in the UI
  (earlier CPU+Screen and CPU+Screen+NPU demos removed): `CPU16` above `NPU4`,
  `SCREEN16` above `GPU4`, `FPGA`, `TSU` and `QPU` alongside, 202 wires. Each
  block has its own bezel **⏻** power switch: SCREEN16 boots/powers the system,
  and **all five XPU power switches (NPU4, GPU4, FPGA, TSU, QPU) are mutually
  exclusive** in the UI (turning one on switches the others off; exactly one
  XPU bit on at a time; CPU16 `xpu_mask` still supports per-bit gating in
  API/tests); disabled XPU prints `NPU4 not present` / `GPU4 not present`.
- Guest `gpumatmul` selects GPU4 via BIOS `XPU_SET_MODE` (TRAP 27) and shares
  the same XPU kernel as `matmul`; `benchmarks/bench_report.py` reports all
  XPU timings with cycles separate from wall-clock; results/methodology in
  `benchmarks/BENCHMARK_RESULTS.md` (cycle breakdown, batch8/64,
  VSE-calibrated energy).
- **TSU p-bit sampler** (`tsu/tsu_pbits.{h,c}`, kind 42): 8-p-bit seeded
  Ising/Boltzmann unit on CPU16's fourth XPU bus (`out[79..98]`, `in[68..84]`,
  `xpu_mask` bit 3, `xpu_mode=3`); loads 8×8 INT4 couplings J (16 words) and 8
  biases h (2 words), anneals/samples with fixed-point sigmoid updates, and
  exposes a clearly-labeled approximate stochastic matmul mapping. Unified
  demo wires it beside NPU4/GPU4/FPGA; sidebar **TSU** tab + `tsu` terminal
  commands control seed/couplings/anneal. Details: `TSU_PBITS.md`.
- **QPU quantum processor** (`quantum/qpu.{h,c}`, kind 44): 2-qubit
  state-vector simulator (`|00>`..`|11>`, Q14 complex amplitudes) on CPU16's
  fifth XPU bus (`out[99..118]`, `in[85..101]`, `xpu_mask` bit 4,
  `xpu_mode=4`); H/X/Z/RZ/CNOT gates, seeded measurement/collapse, optional
  bit-flip noise, probability/Bloch readouts, and Bell / Deutsch–Jozsa /
  2-qubit Grover helpers. Unified demo wires it beside NPU4/GPU4/FPGA/TSU;
  sidebar **QPU** tab shows probabilities and presets. Details:
  `QPU_PROCESSOR.md`.

### Stage 5 — integration & differential testing
- `web/memoryview.js`: live CPU16 RAM hex dump (256 words), disk image browser
  (16 blocks), boot cycle trace (`instr / PC / cycles` with simulated cycles
  reported separately from wall-clock time), and a **Load disk.img** button
  writing the embedded `web/os_disk.js` into WASM FS and booting the OS.
- `tests/diff_vm_ohl.sh` + `experiments/differential_demo.c`: 6 stdin scenarios
  on both `basics-OS/vm --dump-state` and OHL `CPU16`, diffing stdout, final
  `R0..R3`, `PC`, running flag, and instruction counts; simulated cycles
  reported separately from wall-clock ms.

## Repository layout

```text
hardware_sim_lab/
├── Makefile                 # builds/tests OHL; `make wasm`, `make sync-pie`
├── core/                    # OHL engine: signal, component, circuit, scheduler, clock, debugger, compound
├── logic/                   # NAND-derived gates, DFF/REG8, NAND-only 8-bit adder,
│                            #   compound hierarchy (HALF_ADDER..ALU16), REG16/PC16/IR16/REGFILE4X16
├── wasm/                    # ohl_api.{h,c}: integer-handle C API exported to WASM
├── web/                     # plain-JS browser UI (editor, dashboard, waveform, hierarchy,
│                            #   memory/disk hex viewer, soft keyboard, REPL, os_disk.js)
├── memory/                  # Ram16, Disk16 disk controller, SCREEN16, boot/disk loader
├── interconnect/            # Bus16 (SIG_Z resolution), AddrDecoder16
├── cpu/                     # CPU16 control unit + BIOS, embedded os_disk_bytes.h
├── demos/                   # built-in circuit diagram catalogue (demos.h / demos.c)
├── tests/                   # unit + golden + API + Stage 1/2/3 tests, os_golden.sh, diff_vm_ohl.sh
├── experiments/             # m1_demo, stage1/2/3 demos, screen_demo, differential_demo
├── basics-OS/               # 16-bit VM OS + assembler (separate Makefile/git)
│   ├── vm.c                 # thin main (boots from disk.img, --dump-state)
│   ├── cpu/                 # cpu.h / cpu.c: VM state, Opcode, vm_init, vm_run
│   ├── memory/              # memory.h / memory.c: disk/FS constants, boot-sector loader
│   ├── filesystem/          # filesystem.h / .c: fs_read_file, fs_list_files
│   ├── traps/               # traps.h / .c: BIOS device primitives
│   ├── shell/               # shell.h / .c: original C shell (reference, lowercase commands)
│   ├── assembler/           # assembler.c: two-pass label-aware .asm -> disk.img
│   └── kernel.asm, guest_os.asm, os_strings.h, *.asm, disk.img
├── virtual_silicon/         # ported VSE engine (see docs/virtual_silicon)
└── documentation/           # README, usage, roadmap, architecture, isa, tutorials, Hardware_lab
```

## Verification status

| Target | Result |
| --- | --- |
| OHL native tests (`make check`) | 1784 checks, 0 failures; ASan/UBSan clean |
| `./tests/os_golden.sh` | 9/9 OK (disk image, words, transcript, Stage 1/2/3, SCREEN16, VM-vs-OHL differential) |
| `./tests/diff_vm_ohl.sh` | 8/8 cases OK (incl. `int4_npu_matmul`, `int4_gpu_matmul`): identical stdout, final registers, and instruction counts; cycles reported separately (e.g. golden session 463 VM cycles vs 1391 OHL microcycles) |
| `tests/test_npu.c` | NPU4 4×4 INT4 matmul matches C reference; CPU-controlled guest `matmul` output verified on SCREEN16 |
| Stage 4 guest OS (`./build/screen_demo`) | boots `disk.img`; transcript matches `tests/golden/os_session.txt` byte-for-byte |
| OHL adder | 143 NAND/BUF components; all 65,536 input pairs verified |
| Browser (headless Chrome) | hierarchy drill-down, REG8 even port spacing, SCREEN16 power/keyboard/cursor, Memory tab, Load disk.img, 0 console errors |
| `basics-OS` | strict `-Wall -Wextra -Werror -pedantic` build; assembler regenerates byte-identical `disk.img`; ASan/UBSan clean |

Current limitations: flip-flops are modelled as L2 sequential primitives (not
gate-level latches); the guest ISA has no load/store or register-register ALU
yet, so matrix/LLM kernels need the future accelerator path in `roadmap.md`.
Remaining work (tiny-transformer layer-by-layer execution, FP4, cache/SoC
integration, calibrated TSU/QPU silicon models, full mini SoC) is
tracked in `roadmap.md`; banked SRAM tiles + DMA + fused ReLU/ReGLU,
TSU p-bits, 2-qubit QPU, SIMT GPU, programmable FPGA fabric and CPU-attached
programmable FPGA are implemented.

Build and test:

```bash
make check      # 1784 native checks + golden trace
make wasm       # web/ohl.js + web/ohl.wasm + web/os_disk.js
make sync-pie   # copy frontend into Unit-PIE extension
./tests/os_golden.sh
./tests/diff_vm_ohl.sh
```

## Documentation index

- `usage.md` — step-by-step software and hardware instructions
- `roadmap.md` — **future plan** (INT4/FP4 LLM accelerator and beyond)
- `handoff.md` — **start here for a fresh-session agent**: status, paths, constraints, next steps
- `FPGA_PRIMITIVES.md` — OHL `LUT4`/`FDCE`/`BRAM` primitives and VSE `vse/fpga` integration contract
- `TSU_PBITS.md` — TSU 8-p-bit Ising/Boltzmann sampler API, CPU bus, benchmark and stochastic-matmul mapping caveat
- `FPGA_FABRIC.md` — programmable 8-LUT4 + 8-FDCE fabric block API, presets and reuse model
- `QPU_PROCESSOR.md` — 2-qubit QPU state-vector API, gates, measurement, noise and benchmarks
- `VSE_CALIBRATION_REPORT.md` — generated OHL gate-level ↔ VSE cycle/latency calibration report
- `XPU_BENCHMARK_PLAN.md` — multi-XPU plan (FPGA RTL, small INT4 GPU, p-bit TSU, unified benchmark, VSE integration)
- `TINY_TRANSFORMER.md` — fixed tiny LLM contract, VSE baseline, and implementation order
- `architecture.md` — OHL engine design, 3 simulation levels, WASM boundary
- `isa.md` — OHL-16 ISA contract + Stage 4 BIOS traps
- `tutorials.md` — original `basics-OS` kernel/FS/shell concepts
- `Hardware_lab.md` — original prompts and learning roadmap
