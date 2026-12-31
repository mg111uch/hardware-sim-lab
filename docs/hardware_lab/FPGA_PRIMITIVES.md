# FPGA Primitives + VSE FPGA Integration

## OHL FPGA primitives (`fpga/fpga_prims.{h,c}`)

Native 4-state components in the OHL C simulator — no external library or HDL
simulator required:

| Primitive | Kind | Ports | Behaviour |
| --- | --- | --- | --- |
| `LUT4` | `27` | `in[0..3]` -> `out[0]` | 16-bit truth table; default `0x6996` (4-input XOR parity); X/Z inputs propagate X unless all possible outputs agree |
| `FDCE` | `28` | `in[0]=D, in[1]=CE, in[2]=CLR` -> `out[0]=Q` | D flip-flop; sync active-high CLR > CE > hold; initial Q=X |
| `BRAM` | `29` | `in[0..A-1]=addr`, `in[A..A+W-1]=din`, `in[A+W]=we`, `in[A+W+1]=ce` -> `out[0..W-1]=dout` | Synchronous single-port RAM, read-first: on `ce=1` read old `mem[addr]` to `dout`, then write if `we=1`; default OHL-16 shape `256x16` (`A=8,W=16`); `bram_create(name, addr_bits, width)` supports widths 1..32 |

APIs:
- C: `lut4_create/set_table/get_table`, `fdce_create/force/value`,
  `bram_create/bram16_create/write_word/read_word/width/words`.
- WASM/browser: `ohl_lut4_set_table`, `ohl_lut4_get_table`,
  `ohl_fpga_ff_force`, `ohl_bram_create`, `ohl_bram_write`, `ohl_bram_read`.
- UI palette: `FPGA LUT4`, `FPGA FDCE`, `FPGA BRAM 256x16`; terminal:
  `add lut4|fdce|bram`, `lut4 <id> <table>`, `bram write|read <id> <addr> [value]`.
- Tests: `tests/test_fpga.c` (4-state LUT, FDCE priority, BRAM read-first,
  generic widths, handle API).

## What `virtual_silicon/vse/fpga` contributes

`vse/fpga/` is VSE Phase 8 (small FPGA prototype toolchain):

- **`spec.py` — `FPGASpec`**: concrete prototype chip parameters
  (`num_pes`, `macs_per_pe`, `pipeline_depth`; INT4 weights / 16-bit activations
  / 24-bit accumulators; `sram_banks=4`, `sram_words_per_bank=256`,
  `sram_word_bits=32`; ring/mesh NoC; 100 MHz). Built from a VSE
  `HardwareConfig` via `FPGASpec.from_hardware()`.
- **`rtl.py`**: emits SystemVerilog for `vse_pe` (pipelined MAC+accumulator),
  `vse_sram_bank` (sync SRAM, read-first), `vse_router` (ring/mesh hop counter),
  optional `vse_cim_cell`, and `vse_soc_top` (PE array + SRAM + router).
- **`sim.py`**: pure-Python behavioural/cycle simulator — `ComputeArraySim`
  (`run_macs`, `matmul`), `SRAMSim` (bank conflicts), `NoCSim` (hop latency
  matching `vse/core/noc.py`), `PipelineSim`, `vse_cycles_for` (matches VSE
  scheduler arithmetic). It does **not** execute the generated SV text.
- **`validate.py`**: `validate_fpga()` runs six checks — scheduler cycles,
  datapath MAC count, memory bank concurrency/conflicts, NoC hops,
  quantization monotonic/bounded, pipeline steady throughput — and returns an
  `FpgaValidationResult` report.

## How the two systems integrate

1. **`FPGASpec` is the shared contract**: VSE decides chip parameters; OHL
   lowers the same spec onto its own gate-level fabric (`LUT4`, `FDCE`,
   `BRAM`, plus compound adders/multipliers built from OHL gates).
2. **Primitive mapping** (VSE RTL -> OHL primitives):
   - `vse_sram_bank` -> OHL `BRAM` (`addr_bits`/`width` map directly; VSE's
     256x32 bank = `bram_create(name, 8, 32)`; OHL-16 bus uses `bram16_create`).
     Read-first semantics and `ce/we/addr/din/dout` port map match.
   - `vse_pe` -> OHL `LUT4` + `FDCE` netlist (pipelined MAC + accumulator).
   - `vse_router` -> OHL `LUT4` + `FDCE` counter/comparator netlist (hop count =
     `HOP_CYCLES * hops`, same arithmetic as `vse/fpga/rtl.py`).
   - `vse_soc_top` -> OHL circuit wiring the lowered PE array, BRAM banks and
     router.
3. **Verification loop**: simulate the OHL gate-level circuit cycle-by-cycle
   and compare outputs/cycle counts with the VSE `FpgaValidationResult`
   (`ComputeArraySim`, `SRAMSim`, `NoCSim`, `PipelineSim`). This adds real
   gate-level/4-state evidence under VSE's analytical/scheduler predictions
   without `iverilog`/`verilator`; the same `FPGASpec` can later emit the
   SystemVerilog file for a real FPGA toolchain.
4. **Implemented integration (this round)**:
   - `fpga/netlist_ir.py` — small OHL netlist IR/format (`COMPONENT` kinds:
     `LUT4`, `FDCE`, `BRAM`, `FULL_ADDER`, gates; `WIRE`; `CONST`).
   - `fpga/vse_netlist.py` — `FPGASpec -> OHL netlist` emitter for
     `vse_sram_bank` (single BRAM), `vse_router` (LUT4+FDCE target LUTs and
     counter FSM), `vse_pe` (LUT4+FULL_ADDER signed multiplier + FDCE
     accumulator/pipeline; supports `pipeline_depth=0`).
   - `experiments/fpga_netlist_sim.c` (`build/fpga_netlist_sim`) — C loader
     and tiny `SET/STEP/SETTLE/GET/CYCLES` script runner over the OHL core;
     `STEP` settles combinational outputs after each clock.
   - `fpga/vse_netlist.py` also emits flattened `vse_soc_top` (4 PE
     instances, 4 BRAM banks, router, `done = AND(pe_valid)`; bank/router
     ports exposed for testing).
   - `fpga/vse_crosscheck.py` — emits netlists and compares rig results with
     VSE `SRAMSim`, `NoCSim` hop latency, `ComputeArraySim`/`PipelineSim`
     cycles, `validate_fpga` (`all_passed: true`), and a reference `vse_pe`
     pipeline model (including reset/negative/saturation-edge values and
     depth 0).
   - Run: `python3 fpga/vse_crosscheck.py` (`make fpga-check`) — latest
     result: `all_ok: true` in `build/netlist/crosscheck.json`:
     * modules: SRAM 3 values, router 5 src/dst pairs, PE 8 cycles, PE depth-0
     * `vse_soc_top` PE test: OHL post-reset cycles 5 == VSE
       `ComputeArraySim` 5 == `PipelineSim` 5; final PE accumulators/done
       match; `validate_fpga_passed: true`
     * SRAM bank cycle parity: distinct 4-bank words 8 cycles OHL == VSE;
       same-bank conflict 32 cycles OHL == VSE
     * router top latency: 8 busy cycles OHL == `NoCSim` 8
   - Note: router lowering matches `NoCSim.hops` (ring shorter arc, as used
     by `validate_fpga`), which differs from the RTL draft's
     `(src < dst) ? dst-src : src-dst` absolute difference — a VSE
     inconsistency to reconcile upstream (VSE untouched here).
5. **Formal calibration/report path (implemented)**:
   - `fpga/vse_calibration.py` (`make vse-calibrate`) reads
     `build/netlist/crosscheck.json`, computes parity checks + cycle
     calibration factors, and writes:
     * `build/netlist/vse_calibration.json` (schema `ohl_vse_calibration/1`:
       source sha256, spec report, checks with relative errors, calibration
       factors, energy constants from VSE DEFAULT, VSE consumers, caveats)
     * `docs/hardware_lab/VSE_CALIBRATION_REPORT.md` (human report)
   - Latest status: `verified`, max relative error `0.0` — all OHL measured
     cycles/rates equal VSE predictions (`compute_array_cycles` 5/5,
     `pipeline_cycles` 5/5, SRAM distinct 8/8, conflict 32/32, router latency
     8/8, `validate_fpga` all 6 concerns pass).
   - Calibration factors are all `1.0` on the current small model; energy
     constants record VSE DEFAULT 7 nm dynamic values; static/FPGA clock/LUT/
     BRAM calibration remains gated on Phase 2b toolchain + board.
6. **Browser netlist demo (implemented)**:
   - `fpga/export_web_netlists.py` (`make web-netlists`) writes
     `web/netlists/vse_router.net` (43 comps, 130 wires; LUT4+FDCE) and
     `web/netlists/vse_sram_bank.net` (75 comps; BRAM + I/O BUFs).
   - `web/netlist.js` parses `.net` text (`COMPONENT`, `CONST`, `WIRE`) into a
     live OHL circuit via the handle API, configures LUT4 tables and generic
     BRAM widths, settles and auto-lays-out the model.
   - Demo dropdown options in the browser UI: **FPGA netlist demo: VSE router
     (LUT4+FDCE)** and **FPGA netlist demo: VSE SRAM bank (BRAM)**; load via
     `OhlNetlist.fetchNetlist` + `app.loadNetlistDemo`, then Step/Run and
     inspect/wire just like other OHL circuits. Layouts persist as
     `netlist_<name>` backend layouts; `make sync-pie` copies `netlists/`.
   - Verified in browser (`http://localhost:8001/ohl/index.html`): router
     loads 43 components/130 wires; SRAM loads 75 components/74 wires (kind 29
     BRAM), Step advances cycles, zero console errors.
7. **CPU-attached programmable `FPGA` block (implemented)**:
   - `fpga/fpga_block.{h,c}` adds compound kind `FPGA` (API kind `41`) with a
     20-in/17-out XPU bus and a visible subcircuit: 4 programmable `LUT4` +
     4 `FDCE` tiles, `BRAM16`, `REG16`, **two** `PC16` pointers (write/read),
     `DFF` done. A 90-node routing map exposes data inputs (0–15), FF Q
     (16–19), BRAM[rd_ptr] bits (20–35), REG16 bits (36–51), pointer bits
     (52–83), LUT outputs (84–87) and constants 0/1 (88/89).
   - Fully programmable via `FpgaBlockConfig` / `fpga_block_configure`,
     `fpga_block_set_lut`, `set_lut_in`, `set_ff_d/ce/clr`, `set_out`,
     `fpga_block_tick`, `fpga_block_eval_result`, resource setters
     (`set_reg`, `set_wr_ptr`, `set_rd_ptr`, `force_ff`) and matching
     `ohl_fpga_*` WASM APIs; the FPGA tab has programmable full-adder /
     2-bit-counter presets. The same block can be reprogrammed as different
     combinational or sequential circuits.
   - CPU16 has a third XPU bus: out `59..78` (data 59–74, sbus 75–78), in
     `51..67` (result 51–66, done 67); `xpu_mask` bit 2 enables it and
     `xpu_mode=2` selects it via BIOS trap 27. Existing NPU/GPU buses and
     guest OS transcript are unchanged.
   - Legacy XPU operations preserved: `load_w` installs the legacy nibble LUT
     config, `load_a` writes BRAM at auto-incrementing write pointer, `exec`
     evaluates the programmed fabric against BRAM[rd_ptr], `read` drives a raw
     BRAM word to the bus. Helpers/API: `fpga_block_*` in C and
     `ohl_fpga_*` in WASM (`fpga_panel.js` uses them).
   - Demo `cpu16_xpus` wires CPU16 + SCREEN16 + NPU4 + GPU4 + FPGA + TSU + QPU
     (202 wires) with per-XPU bezel power switches. Browser sidebar **FPGA** tab provides
     usage instructions and live controls; terminal supports
     `fpga [id] lut|write|load|exec|read|clear`. Double-clicking the block
     opens its internal primitives in the hierarchy view. Guest shell command
     `fpga` calls new BIOS TRAP 28 (`FPGA_RUN`: exec with `R2` data, returns
     `R0`/`R1`, prints `FPGA result: <n>` to SCREEN16); program the FPGA via
     the FPGA tab presets/API, then type `fpga` at the OS prompt.
8. **Next integration step**: deeper VSE calibration once FPGA measurements
   exist (clock/LUT/BRAM/DSP/static power); optional larger netlist viewer
   (zoom-to-fit already handles netlist layouts).
