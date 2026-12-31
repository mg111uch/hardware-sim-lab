# Hardware Sim Lab

A from-scratch C11 lab for computer architecture, operating systems, and hardware
simulation: **basics-OS** (16-bit VM + assembler + guest OS), **OHL** (digital
logic simulator + WASM browser frontend, OHL-16 CPU, INT4 NPU4/GPU4), and a
ported **VSE** (Virtual Silicon Engine) design-space oracle.

## Docs

| Module | README | Details |
| --- | --- | --- |
| Hardware Sim Lab | [`docs/hardware_lab/README.md`](docs/hardware_lab/README.md) | Architecture, implemented milestones, test baseline |
| Hardware Sim Lab — handoff | [`docs/hardware_lab/handoff.md`](docs/hardware_lab/handoff.md) | Fresh-session entry point, constraints, next steps |
| Hardware Sim Lab — usage | [`docs/hardware_lab/usage.md`](docs/hardware_lab/usage.md) | New-user guide (OS, UI, CLI, building) |
| Hardware Sim Lab — ISA/plan | [`docs/hardware_lab/isa.md`](docs/hardware_lab/isa.md), [`XPU_BENCHMARK_PLAN.md`](docs/hardware_lab/XPU_BENCHMARK_PLAN.md) | OHL-16 ISA; multi-XPU roadmap |
| FPGA primitives + VSE bridge | [`docs/hardware_lab/FPGA_PRIMITIVES.md`](docs/hardware_lab/FPGA_PRIMITIVES.md) | `LUT4`/`FDCE`/`BRAM` primitives and `vse/fpga` integration mapping |
| Virtual Silicon Engine | [`docs/virtual_silicon/README.md`](docs/virtual_silicon/README.md) | Model-specific AI-silicon design-space/power/area oracle |
| VSE — findings/fixes | [`docs/virtual_silicon/Findings.md`](docs/virtual_silicon/Findings.md), [`IssuesFix.md`](docs/virtual_silicon/IssuesFix.md) | Research findings and issue resolutions |

Benchmark results and methodology: [`benchmarks/BENCHMARK_RESULTS.md`](benchmarks/BENCHMARK_RESULTS.md).

## Quick usage

Prerequisites: `gcc`, `make`, `python3`; `emscripten` only for the browser build.

```bash
# Build + run native tests + golden trace
make check

# Try basics-OS (VM + guest OS shell)
cd basics-OS && make && ./vm disk.img
# at os>: help / ls / cat prog / run prog / exit

# Try OHL in the browser
make wasm
cd web && python3 -m http.server 8000   # open http://localhost:8000

# Rebuild benchmark results
make build/xpu_bench && ./build/xpu_bench && python3 rtl/sim_npu4.py
python3 benchmarks/bench_report.py

# VSE FPGASpec -> OHL netlist emitter + cross-check (auto-builds simulator)
python3 fpga/vse_crosscheck.py
# Formal OHL -> VSE calibration artifact + report
make vse-calibrate
```

In the browser, select a demo circuit (including **FPGA netlist demo: VSE
router / SRAM bank** under the circuit dropdown), drag components to move them,
wire ports by clicking output → input, and use **Step 1 / Run**. Load the complete
CPU+SCREEN+NPU+GPU circuit: click **⏻** on SCREEN16 to boot, power one XPU
(NPU4 or GPU4; mutually exclusive), then type `matmul` (NPU4) or `gpumatmul`
(GPU4) at the `os>` prompt. Component positions auto-save to the backend and
restore on reload. Optional PIE integration: `make sync-pie` copies the web app
into `~/Hello/Agentic_Unit_PIE/codebase/frontend/ohl/`.
