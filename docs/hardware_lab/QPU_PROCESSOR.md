# QPU — 2-Qubit State-Vector Quantum Processor

## Block (`quantum/qpu.{h,c}`, kind `QPU` = 44)

- 2 qubits, basis states `|00>, |01>, |10>, |11>`; complex amplitudes stored
  as Q14 fixed-point int32 real/imag arrays (no external math library).
- XPU-compatible 20-in/17-out bus:
  - `in[0..15]` data word (encoded gate)
  - `in[16]` `load_w`: apply encoded gate
  - `in[17]` `load_a`: reset to `|00>`
  - `in[18]` `exec`: measure/collapse with seeded PRNG; result to `out[0..15]`
  - `in[19]` `read`: drive last measured state (`0..3`)
  - `out[16]` done
- Encoded gate word: bits[3:0] gate (`0=H, 1=X, 2=Z, 3=RZ, 4=CNOT, 5=RESET`),
  bit4 = q1/control, bit5 = q2/target, bits[11:8] = RZ angle index (2π/16).
- Gates: `qpu_gate_h/x/z`, `qpu_gate_rz` (table cos/sin, Q14),
  `qpu_gate_cnot`; all preserve normalized state up to fixed-point rounding.
- Readouts: `qpu_probability_q16` (0..65536), `qpu_bloch_z_q14`,
  `qpu_amplitude` (Q14 real/imag), `qpu_measured`, `qpu_cycles`.
- Measurement: weighted sample from `|amplitude|²`, seeded xorshift32; state
  collapses to measured basis state. Optional `qpu_set_noise(permille)` applies
  a per-measurement bit-flip error (0..1000‰).
- Algorithm helpers/benchmarks: `qpu_bell`, `qpu_deutsch_jozsa(q, balanced)`,
  `qpu_grover2(q, marked_state)`.

## CPU16 attachment

- Fifth XPU bus: `out[99..114]` data, `out[115..118]` strobes, `in[85..100]`
  result, `in[101]` done; `xpu_mask` bit 4; BIOS `XPU_SET_MODE` (TRAP 27)
  value 4 selects QPU. Guest shell/transcript unchanged.
- Unified `cpu16_xpus`: CPU16 + SCREEN16 + NPU4 + GPU4 + FPGA + TSU + QPU
  (7 components, 202 wires); all five XPUs have mutually exclusive UI power
  switches.
- Browser sidebar **QPU** tab: Bell / Deutsch–Jozsa / Grover presets, gates,
  measure/reset, seed, probabilities `|00>..|11>`, Bloch-z and amplitude.

Tests: `tests/test_qpu.c` (Bell probabilities, seeded collapse, X/Z/RZ/CNOT,
Deutsch–Jozsa constant/balanced, Grover all 4 marked states, CPU bus attach,
API).
