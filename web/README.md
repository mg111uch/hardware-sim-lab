# OHL Browser Frontend (plain JS + WASM)

## Build & run

```bash
sudo apt install emscripten   # one-time
make wasm                     # generates web/ohl.js + web/ohl.wasm
cd web && python3 -m http.server 8000
# open http://localhost:8000 in your browser
```

`make check` still runs all native C tests; both frontends use the exact same
C core (`core/`, `logic/`, `wasm/ohl_api.c`).

## Viewing inside the Unit-PIE app

The OHL app is registered in `~/Hello/Agentic_Unit_PIE/codebase/frontend/extensions.js`
as the **OHL hardware lab** extension (chip icon in the left extensions bar), served
from `codebase/frontend/ohl/` at `/ohl/index.html` by the running PIE server
(e.g. `http://localhost:8001`). After changing any file in this `web/` directory,
run `make sync-pie` from the lab root to rebuild WASM and copy the files into the
PIE frontend. (A symlink cannot be used here because Starlette's static handler
rejects symlinks that escape `frontend/`.)

## What's here

| File | Role |
| --- | --- |
| `index.html`, `style.css` | UI shell, toolbar, palette, sidebar tabs |
| `api.js` | Promise-based wrapper over the C/WASM handle API |
| `model.js` | Layout coordinates, auto-layout, JSON export/import, backend layout apply |
| `netlist.js` | `.net` parser/loader for FPGA netlist demos (`LUT4`/`FDCE`/`BRAM`/gates) |
| `fpga_panel.js`, `tsu_panel.js`, `fabric_panel.js` | Sidebar FPGA / TSU / programmable fabric usage/control panels |
| `netlists/` | Generated demo netlists: `vse_router.net` (43 comps), `vse_sram_bank.net` (75 comps) |
| `editor.js` | Canvas circuit editor (place, drag, wire, delete, zoom/pan, signal colors) |
| `dashboard.js` | Primary input toggles, component/wire tables, waveform timeline |
| `terminal.js` | `OHL>` REPL (type `help` for commands) |
| `main.js` | Bootstrap, toolbar actions, run loop |

## Quick start in the UI

- **Starter circuit**: 4-NAND XOR + D flip-flop. Click input toggles (or
  double-click an input on canvas), press **Step 1** or **Run**.
- **FPGA netlist demos**: pick **FPGA netlist demo: VSE router (LUT4+FDCE)**
  or **FPGA netlist demo: VSE SRAM bank (BRAM)** in the circuit dropdown
  (`netlists/*.net`); step to watch LUT4/FDCE/BRAM signals, drag to rearrange
  (positions auto-save). Regenerate netlists with `make web-netlists`.
- **Demo Adder**: loads the NAND-only 8-bit ripple-carry adder (143 gates),
  pre-drives `0x5A + 0x3C`, steps once; wheel-zoom and drag to explore.
- **Grid & wiring (Logisim-style)**: everything snaps to a 10-unit grid;
  component ports sit on grid lines. Click a port, click as many bend points as
  you want (only horizontal/vertical segments are created, snapped to grid
  intersections), then click an opposite-direction port to connect. A quick
  press-drag-release between two ports also works for a single H/V route.
  `Esc` or right-click cancels a pending wire. Wires are orthogonal polylines
  whose color follows the driving signal (`0/1/X/Z`) live. In Select tool,
  drag a vertical or horizontal wire segment to reshape it (overlaps/loops are
  rejected).
- **Components**: ANSI gate symbols (AND/NAND D-shape, OR/NOR/XOR curved shape,
  NOT/BUF triangle), DFF, and a wide grid-aligned 8-port REG8 block. Drag moves
  components in grid steps; **Delete** tool or `Delete` key removes components;
  wires can be removed from the Wires tab.
- **Hierarchy view**: double-click a compound block (or click **⤢ open** in the
  Inspector) to drill into its internal subcircuit with live gate signals.
  `cpu16` opens onto `cpu_alu`, `cpu_rf`, `cpu_pc`, `cpu_ir`, `cpu_ram`,
  `cpu_bus`, `cpu_dec`; drilling through `cpu_alu → add16 → add_lo → fa0 → ha1`
  shows the 5 individual NAND gates of a half adder. Breadcrumb crumbs / **↑ Up**
  navigate back (`OHL> open`, `up`, `root`).
- **Signals**: double-click a component row or an output port to pin it to
  the Waveform panel in the bottom half of Inspector (up to 8 traces). Drag
  the horizontal divider between Inspector and Waveform to resize them; the
  split is remembered in localStorage.
- **Save / Load**: backend layout persistence (`/ohl/api/layouts/<demo>`);
  component positions auto-save after dragging (debounced) and restore on
  reload — the Save / Load buttons still work manually.
  **Export / Import JSON** includes wire bend points (`route`), component
  positions and input values.
- **Screen / booted OS**: load `CPU16 + SCREEN + NPU4 + GPU4 + FPGA + TSU (complete circuit)`
  (`demo cpu16_xpus`) — `SCREEN16` is wired to the CPU's char/strobe outputs; the
  FPGA and TSU sidebar tabs (and `OHL> fpga`/`tsu` commands) control their buses
  and starts blank. Click the **⏻** switch on the monitor's bottom bezel to
  boot the embedded OS to `OS BOOTED!` + `os>` (blinking cursor at the prompt),
  then type `HELP`, `LS`, `RUN PROG`, `EXIT` on the soft keyboard or your
  computer keyboard; clicking **⏻** again powers off.
- **Using GPU4 / NPU4**: in the complete circuit, boot the SCREEN16 first, then
  click the **⏻** bezel switch on **GPU4** (or **NPU4**). Only one XPU can be
  powered on at a time — powering one on automatically switches the other off,
  so they never clash on the CPU bus. At the `os>` prompt type `gpumatmul` and
  press ENTER to run the 4×4 INT4 GPU matmul (`matmul` runs the NPU4 version);
  the result prints on SCREEN16. Use `help` at `os>` for all guest commands.
- **Terminal**: `help`, `add nand g1`, `connect 1 0 2 0`, `set 1 1`,
  `step 5`, `inspect`, `tree <id>`, `open <name>`, `demo half_adder`,
  `cpu bootdisk`, `screen`, `save`, `export`.
