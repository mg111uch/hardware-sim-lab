# SystemVerilog RTL (Phase 2b)

Synthesizable mirror of the OHL `NPU4` INT4 matrix engine. OHL's C simulator
remains the golden reference; these RTL files are the FPGA synthesis target.

| File | Role |
| --- | --- |
| `npu4_pe.sv` | Signed INT4 MAC PE (`sum_{k=0..3} A[i][k]*W[j][k]`) |
| `npu4.sv` | 4-PE NPU4 top with `load_w/load_a/exec/read` strobes and packed output |
| `tb_npu4.sv` | Testbench replaying the canonical `benchmarks/matmul4x4.h` golden vectors |
| `sim_npu4.py` | Behavioral check of the RTL algorithm (no HDL toolchain required) |
| `check_sv.py` | Structural lint for synthesizable SV |

## Run now (no toolchain)
```bash
python3 rtl/check_sv.py
python3 rtl/sim_npu4.py
python3 benchmarks/bench_report.py
```

## Toolchain policy (own implementation, no external dependency)
The project deliberately uses its own dependency-free SV structural lint and
behavioral simulator (`rtl/check_sv.py`, `rtl/sim_npu4.py`). External HDL
simulators are **not required**; `tb_npu4.sv` remains as the synthesis-target
testbench reference. Expected behavior: `NPU4 SV testbench PASS: 4x4 INT4
matmul, 17 clock cycles` (8 tile loads + 1 exec + 4 PE rows + 4 result reads).

## FPGA integration (remaining)
- Synthesize `npu4.sv` on Arty A7 / DE10-Lite / Basys 3; map CPU16 MMIO to
  `data_in/load_w/load_a/exec/read`, UART/display to SCREEN16.
- Hardware-in-the-loop differential test vs `basics-OS/vm`, OHL C sim, and
  VSE's `vse/asic/physical.py` area/timing estimates.
