# OHL Architecture

OHL is a deterministic, dependency-free C11 hardware simulation laboratory.

## Simulation levels

| Level | Scope | Implementation |
| --- | --- | --- |
| L1 | Gates, wires, signals, flip-flops | `core/`, `logic/` |
| L2 | ALU, registers, RAM, cache, buses | `logic/`, `memory/` |
| L3 | CPU, GPU, NPU, p-bit TSU | `cpu/`, `gpu/`, `npu/`, `tsu/` |

## Engine model (M1)

- **`Signal`**: four-valued (`0`, `1`, `X` unknown, `Z` high-impedance).
- **`Component`**: named block with input/output port arrays, an optional
  combinational `eval()`, and an optional edge-triggered `clock()`.
- **`Wire`**: one driver output → one destination input; duplicate drivers
  on the same input are rejected for determinism.
- **`Scheduler`**: Kahn topological sort of combinational dependencies.
  Outputs of sequential components are treated as primary sources during
  combinational settling, so state-holding feedback is allowed while
  combinational loops are rejected.
- **`circuit_step()`**:
  1. settle combinational logic in topological order until stable;
  2. invoke all `clock()` callbacks with no propagation between them
     (simultaneous edge-triggered update);
  3. propagate sequential outputs and increment the cycle counter.
- **Ownership**: `circuit_add()` takes ownership of a component;
  `circuit_strdup()` stores generated names in a circuit-owned arena;
  `circuit_destroy()` frees everything.

## Browser frontend (WASM + plain JS)

```
           portable C11 core (core/, logic/, cpu/, gpu/, ...)
                  /                              \
     native gcc (tests/CLI)             emcc -> web/ohl.js + ohl.wasm
     make check, golden traces          plain JS UI (web/)
```

- The C core is the **single source of truth**; Emscripten is a build target,
  not a runtime library dependency. `core/` and `logic/` stay portable C11.
- **Boundary rules** (`wasm/ohl_api.{h,c}`):
  - Integers handles only; no raw C pointers cross into JS.
  - `EMSCRIPTEN_KEEPALIVE` is a no-op on native builds, so the exact same API
    is compiled and tested with `gcc` in `tests/test_api.c` and with `emcc`
    for the browser.
  - Structured buffers (`ohl_signal_buffer`) replace per-signal JS calls for
    fast rendering; `Signal` values `0/1/X/Z` map directly to `SIG_*`.
  - `FILE*` text dumps remain a native/CLI convenience; the browser consumes
    structured snapshots.
- **UI capabilities** (`web/`): interactive canvas circuit editor (place, move,
  wire, delete gates; live 4-state signal colors), trace/inspector dashboard
  (component table, waveform timeline), `OHL>` terminal REPL, and JSON
  circuit save/load (file download/upload + browser `localStorage`).
- **JSON ownership**: JS owns coordinates and UI metadata; C exports topology
  via `ohl_circuit_to_json`. Loading JSON in JS rebuilds the circuit through
  the C API, so C needs no external JSON parser.
- **Responsiveness**: start with chunked stepping on the main thread; move the
  WASM instance into a Web Worker before large GPU/NPU/LLM workloads.
- **Determinism**: seeded custom PRNG (no `rand()`) lets native and browser
  runs produce identical golden traces.

## Rules

1. Deterministic by default; stochastic/p-bit mode must be explicitly seeded.
2. Report simulated hardware cycles and wall-clock simulation time separately.
3. Every system ships with a diagram, implementation, demo, and comparison.
4. No third-party runtime libraries.
