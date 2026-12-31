# Usage Guide (New User)

Start here to build and run both halves of the lab: the **`basics-OS` software
stack** and the **OHL hardware simulator**.

## Prerequisites (Ubuntu 26.04)

```bash
sudo apt update
sudo apt install build-essential emscripten
```

Verify: `gcc --version`, `make --version`, `emcc --version`.

---

## Part 1 — Software: `basics-OS`

A 16-bit virtual machine with an assembler, virtual disk, file system, and
terminal OS.

### Build

```bash
cd ~/Hello/hardware_sim_lab/basics-OS
make
```

Produces:
- `./vm` — the emulator
- `./build/assembler` — the `.asm` → `disk.img` assembler

### Run the OS

```bash
./vm disk.img
```

Example session (type or pipe the commands):

```text
OS BOOTED!

os> HELP
os> LS
os> CAT PROG
os> RUN PROG
os> RUN TXT
os> EXIT
```

Expected highlights: `LS` lists `PROG`, `TXT`, `KERN`; `RUN PROG` prints
`R0 = 15` (LOAD 5; MUL 3; PRINT; HALT); `RUN TXT` prints `HI!`; `EXIT` prints
`Shutting down MCS...`.

Non-interactive example:

```bash
printf 'HELP\nLS\nRUN PROG\nEXIT\n' | ./vm disk.img
```

### Rebuild the disk image from assembly

`build/assembler` reads `kernel.asm`, `program.asm`, and `hello_file.asm` from
the current directory and writes a 4096-byte `disk.img` containing three files
(`PROG`, `TXT`, `KERN`):

```bash
cp disk.img disk.img.bak          # keep the original
./build/assembler my_disk.img     # or: ./build/assembler disk.img
./vm my_disk.img
```

Edit `program.asm` or `hello_file.asm`, reassemble, and run again — no C
changes needed.

### ISA and disk layout quick reference

- 16-bit instruction: `[15:12] opcode | [11:8] reg | [7:0] imm8`
- Opcodes: `0 HALT`, `1 LOAD`, `2 PRINT`, `3 ADD`, `4 SUB`, `5 CMP`, `6 JZ`,
  `7 JMP`, `8 TRAP`, `9 MUL`, `10 DIV`
- TRAPs: `0 EXIT`, `1 PRINT_CHAR` (R0), `2 READ_CHAR` (→R0), `4 EXEC`
  (R1=0 PROG / 1 TXT), `5 LIST_FILES`, `6 CREATE_FILE`, `7 SHELL`
- `disk.img`: block 0 = boot sector/kernel, block 1 = FS directory,
  blocks 2..15 = file data (128 words per block)

### Modular source map (`basics-OS/`)

| Path | Purpose |
| --- | --- |
| `vm.c` | `main()` only: init VM, load boot sector, run |
| `cpu/cpu.h`, `cpu/cpu.c` | `Opcode`, `VM`, `vm_init()`, `vm_run()` |
| `memory/memory.h`, `memory/memory.c` | Disk/FS constants, `load_boot_sector()` |
| `filesystem/filesystem.h`, `.c` | `fs_read_file()`, `fs_list_files()` |
| `traps/traps.h`, `.c` | `handle_trap()` syscall dispatcher |
| `shell/shell.h`, `.c` | `shell_loop()` (`os>` prompt) |
| `assembler/assembler.c` | Assembles `.asm` files into `disk.img` |
| `vm_os.c`, `vm_assembler.c`, `vm_stack.c`, `vm_branch.c`, `stack.c` | Standalone tutorial snapshots (compile individually with `gcc -o demo vm_os.c && ./demo`) |

---

## Part 2 — Hardware: OHL (Open Hardware Laboratory)

A C11 digital logic simulator with a browser frontend. One C core compiles both
natively (tests/CLI) and to WebAssembly (browser).

### Native build and tests

From the lab root (`~/Hello/hardware_sim_lab`):

```bash
make              # builds build/ohl_tests and build/m1_demo
make check               # 808 unit checks + golden trace comparison
./build/m1_demo          # NAND-only 8-bit adder trace
./build/stage1_disk_demo # load basics-OS/disk.img into OHL-16 RAM + disk controller
./build/stage2_alu_demo  # hierarchical ALU16, reg file and PC demo
./build/stage3_cpu_demo  # OHL-16 CPU booting basics-OS/disk.img
```

Expected `m1_demo` output:

```text
OHL M1: NAND-only 8-bit ripple-carry adder
components=143 wires=252
A = 0x5A (01011010)
B = 0x3C (00111100)
SUM = 0x96 (10010110)
C=0 Z=0
...
cycles=3 components=143 wires=252
```

### Browser UI

```bash
make wasm
cd web
python3 -m http.server 8000
```

Open `http://localhost:8000`.

**First steps in the UI:**
1. The starter circuit is a 4-NAND XOR feeding a D flip-flop, with `a=1, b=0`.
   Click **Step 1** and watch the DFF capture the XOR output on the clock edge.
   Double-click input `a` on the canvas or click its `0/1` button in the
   Inspector: combinational outputs change immediately, but the DFF holds its
   value until the next clock edge.
2. Use the **Load circuit…** dropdown to load a built-in circuit diagram:
   `Half adder from 5 individual NAND gates`, `Starter: 4-NAND XOR + DFF`,
   `Compound full adder`, `8-bit NAND adder (143 gates)`,
   `8-bit compound adder`, `16-bit ALU`, `16-bit register file + PC`,
   `16-bit RAM + bus + disk controller`, `OHL-16 CPU running program.asm`, and
   `Booted MCS OS on CPU16 + screen` (SCREEN16 displaying the full booted OS).
   Toggle input bits in the Inspector and press **Step 1** or **Run** to watch
   signals propagate.
3. **Waveform tab**: double-click a component row (or an output port) to pin
   up to 8 signals and see their history over cycles.

### Canvas editor controls

| Action | How |
| --- | --- |
| Place a gate | Click a part in the left palette, then click the canvas (Shift keeps placing) |
| Move a component | Drag it — movement snaps to the 10-unit grid |
| Draw a wire (multi-node) | Click a port, click bend points on grid dots (horizontal/vertical segments only), then click an opposite-direction port |
| Quick wire | Press on a port, drag to an opposite port, release |
| Cancel wire | `Esc` or right-click |
| Toggle a BUF input | Double-click it on canvas, or click its value button in Inspector |
| Delete | Choose the **Delete** tool, or select a component and press `Delete`; wires can also be removed in the Wires tab |
| Zoom / pan | Mouse wheel to zoom, middle-drag or drag empty canvas to pan; `F` fits all components |

Wires are orthogonal polylines on grid intersections and change color with the
driving signal: **green = 1**, **gray = 0**, **amber = X** (unknown),
**purple = Z** (high-impedance).

### SCREEN16 — displaying the booted OS

`SCREEN16` (`OHL_K_SCREEN`) is a character display peripheral:
- **in[0..15]** = character data (low byte = ASCII), **in[16]** = write strobe,
  **out[0]** = ready. On a clock edge with strobe high it latches the character.
- `OHL> screen attach <screen_id> <cpu_id>` attaches it to a `CPU16`'s console
  stream; `ohl_screen_text()` drains every character the CPU prints (including
  full strings from built-in trap services) onto the display.
- Load the complete **CPU16 + SCREEN16 + NPU4 + GPU4 + FPGA + TSU + QPU** circuit (`OHL> demo
  cpu16_xpus`) — SCREEN16 is wired to the CPU's char/strobe outputs. The screen starts
  blank; click the **⏻** power switch on the SCREEN16 monitor's bottom bezel
  to boot the embedded `basics-OS/disk.img` (`cpu/os_disk_bytes.h`), then watch
  instructions execute one by one until `OS BOOTED!` and the `os>` prompt with
  a blinking cursor on the same line appear. No commands are pre-run — type
  lowercase `help`, `ls`, `cat prog`, `run prog`, `run txt`, `matmul`,
  `gpumatmul`, `fpga`, `exit` using the
  soft keyboard below or your computer's keyboard (uppercase commands are
  rejected). Unknown commands print `Unknown command` / `Type help for
  available commands.`; extra arguments print `Usage: <cmd>` and unknown
  filenames print `File not found: PROG/TXT`. Typing `exit` prints
  `Shutting down MCS...` and then automatically powers the screen off.
  Clicking the highlighted **⏻** switch also powers off (clears the screen).
- **Stage 4 guest OS**: the boot banner, `os>` shell, and lowercase
  `help / ls / cat / run / matmul / gpumatmul / fpga / tiny / exit` are OHL-16 assembly in
  `basics-OS/guest_os.asm` on `disk.img`,
  executed by CPU16; the screen/keyboard/disk traps are a small BIOS in
  `cpu/cpu16.c`. `basics-OS/vm` runs the same guest OS transcript.
- **How to use GPU4 (and NPU4)**: load the complete `cpu16_xpus` circuit, click
  the SCREEN16 **⏻** bezel to boot, then click the **⏻** bezel on GPU4 or NPU4.
  Only one of the five XPUs (NPU4, GPU4, FPGA, TSU, QPU) can be powered on at a
  time — turning one on automatically powers all others off (guaranteed no
  bus clash; the CPU `xpu_mask` carries a single XPU bit). At the `os>` prompt
  type `gpumatmul` + ENTER for the GPU4
  4-lane INT4 matmul, or `matmul` + ENTER for NPU4; the result prints on
  SCREEN16. `help` lists guest commands. Component positions auto-save on
  drag and restore on reload.
- **How to run the tiny accelerator and see it on SCREEN16**: boot
  `cpu16_xpus` by clicking SCREEN16's **⏻**, then type `tiny` + ENTER at
  `os>`. BIOS TRAP 29 runs the built-in SRAM/DMA/NPU fused ReGLU MLP demo and
  prints `TINY ACCEL OK: SRAM 4x512 DMA 26w/7c GEMM 82c FUSE 20c CYC 103`
  and `OUT: 11 15 13 11` on SCREEN16. It then runs the full fixed tiny
  transformer (`D=16, H=4, L=2, seq=8`) through the same SRAM/DMA/NPU path and
  prints `TINY LAYER OK: L2 S8 ...`, `L0 OUT: -63 60 -127 -76`,
  `L1 OUT: -62 59 -128 -73`, and `ARGMAX: 6 1196`. No extra XPU bezel is
  needed for this demo; custom code can call TRAP 29 or the `cpu16_tiny_*`
  descriptor/status API (SRAM 4×512 words, packed INT8/INT4 buffers, DMA load
  from disk/shared memory, fused ReLU/ReGLU), or
  `tiny_transformer_hw_prefill()` for golden-matching logits/trace.
- **How to program FPGA and view its output on SCREEN16**: load `cpu16_xpus`,
  click SCREEN16's **⏻** to boot, click FPGA's **⏻** to attach it, then open
  the **FPGA** sidebar tab. Use **Programmable: full adder** or **2-bit
  counter** (or the legacy LUT/BRAM controls) to configure the CPU-attached
  fabric. At the `os>` prompt type `fpga` + ENTER: BIOS TRAP 28 executes the
  programmed FPGA with `R2` data, returns result in `R0` (`R1` = present/ok),
  and prints `FPGA result: <decimal>` on SCREEN16. `fpga` consumes extra
  tokens on its line; custom guest programs can call `TRAP 28` directly to
  test arbitrary `R2` input values.
- **Memory tab**: live RAM hex dump, disk image browser (16 blocks), boot
  cycle trace (`instr / PC / cycles` plus simulated cycles reported separately
  from wall-clock time), and a **Load disk.img** button that loads the embedded
  `basics-OS/disk.img` into WASM FS and boots the OS.
- **Differential test**: `./tests/diff_vm_ohl.sh` runs 6 stdin scenarios on
  both `basics-OS/vm` and OHL `CPU16`, diffs stdout and final registers /
  instruction counts, and reports simulated cycles vs wall-clock ms separately.
- **Scrollable screen**: hover the wheel over the SCREEN16 monitor to scroll
  back through its full text (a green scrollbar on the right shows position);
  wheel elsewhere on the canvas still zooms.
- **Soft keyboard**: shown directly below the canvas whenever a SCREEN16 is
  present. Click keys (or type on your physical keyboard) to build a command,
  `⌫` to backspace, `ENTER` to send it into the attached CPU16's OS shell — the
  typed characters echo on the screen and the OS response appears live.
  (The Inspector tab shows only a compact CPU16 status line, no console text.)
- Terminal: `OHL> cpu bootdisk <id>`, `OHL> cpu feed <id> <text>`,
  `OHL> screen <id>`, `OHL> screen clear <id>`.

### Programming the CPU-attached FPGA and viewing output on SCREEN16

The `FPGA` block in circuit 15 (`cpu16_xpus`) is a programmable fabric:
4 LUT4 + 4 FDCE tiles, 1 BRAM16, 1 REG16 result register, 2 PC16 pointers
(write/read) and 90 routing nodes:

- `0..15` data inputs · `16..19` FF Q · `20..35` BRAM[rd_ptr] bits
- `36..51` REG16 bits · `52..67` write pointer bits · `68..83` read pointer
  bits · `84..87` LUT outputs · `88` const0 · `89` const1

**Step-by-step using the browser UI**
1. Load circuit **15** (`CPU16 + SCREEN + NPU4 + GPU4 + FPGA + TSU`).
2. Click the **⏻** switch on **SCREEN16** to boot the guest OS; wait for `os>`.
3. Click the **⏻** switch on **FPGA** to power its XPU bus (`xpu_mask` bit 2).
4. Open the **FPGA** sidebar tab. Click **Programmable: full adder** (or
   **Programmable: 2-bit counter**) to program the fabric. The legacy controls
   (`Set LUT`, `Write BRAM`, `Exec LUT`, `Read BRAM`) remain available; `Reset
   config` restores legacy nibble mode.
5. Type **`fpga`** + ENTER at the `os>` prompt. BIOS TRAP 28 executes the
   programmed fabric with `R2 = 1` (from the shell line parser), returns the
   result in `R0` (`R1 = 0` present), and prints
   `FPGA result: <decimal>` on SCREEN16. For the full-adder preset with
   `R2 = 1` (A=1, B=0, Cin=0), the screen shows `FPGA result: 1`.
6. If FPGA is powered off/missing, the same command prints
   `FPGA not present`.

**Using the C/WASM API or terminal**
- Configure fabric: `ohl_fpga_reset_config`, `ohl_fpga_set_lut_table`,
  `ohl_fpga_set_lut_in`, `ohl_fpga_set_ff_d/ce/clr`, `ohl_fpga_set_out_bit`;
  resources: `ohl_fpga_set_reg`, `ohl_fpga_set_wr_ptr`, `ohl_fpga_set_rd_ptr`.
- `OHL>` terminal: `fpga lut 0x8888`, `fpga write 4 3`, `fpga exec 4`,
  `fpga read 4`, `fpga clear` operate the legacy path; the **Programmable**
  buttons in the FPGA tab program the general fabric.
- Guest/programmers can call BIOS **TRAP 28** directly after setting `R2` to
  any data/address value; it returns the result in `R0` and prints it.

### Hierarchy / gate-level view

`CPU16`, `ALU16`, `HALF_ADDER` and other compound blocks can be opened to see
the individual logic components inside them:

- **Double-click a compound block** on the canvas (or click **⤢ open** in its
  Inspector row, or `OHL> open <id|name>`) to enter its internal subcircuit.
- A breadcrumb bar above the canvas shows the path, e.g.
  `OHL-16 CPU running program.asm › cpu16 › cpu_alu › add16 › add_lo › fa0 › ha1`,
  and provides **↑ Up** / clickable crumbs to navigate back (`OHL> up`, `OHL> root`).
- Internal views are **read-only**; Step / Run / Reset still drive the root
  circuit, so every gate's live signal colors and Inspector chips update.
- `cpu16` opens directly onto its seven datapath blocks: `cpu_alu`, `cpu_rf`,
  `cpu_pc`, `cpu_ir`, `cpu_ram`, `cpu_bus`, `cpu_dec`. Drilling down through
  `cpu_alu → add16 → add_lo → fa0 → ha1` reaches the 5 individual NAND gates of
  a half adder with live signals. The `half_adder` dropdown demo also shows a
  flat half adder built from 5 NAND gates with toggleable `a` / `b` inputs.

### Save, load, and REPL

- **Save / Load (backend layout)**: drag components in a built-in circuit and
  click **Save** — positions are posted to the PIE server
  (`POST /ohl/api/layouts/<demo>`) and written to
  `Agentic_Unit_PIE/codebase/frontend/ohl/layouts/<demo>.json`, keyed by
  component name. **Load** (or selecting the circuit again, even in a fresh
  browser with empty `localStorage`) restores that layout for everyone.
  `DELETE /ohl/api/layouts/<demo>` resets a demo to its default auto-layout.
  Note: the PIE server must be (re)started to load `ohl_routes.py`.
- **Export JSON / Import JSON**: download/upload circuit files including
  component positions, input values, and wire bend points.
- **`OHL>` terminal tab** (type `help` for all commands):
  ```text
  OHL> new
  OHL> add buf a
  OHL> add buf b
  OHL> add nand g
  OHL> wires
  OHL> connect 2 0 4 0
  OHL> connect 3 0 4 1
  OHL> set 2 1
  OHL> set 3 1
  OHL> step 1
  OHL> inspect
  OHL> add alu16 alu
  OHL> tree <id>           (count nested components inside a compound)
  OHL> open cpu16          (drill into a compound's internal subcircuit)
  OHL> up | root           (navigate one level up / back to root)
  OHL> demo list           (list built-in circuits)
  OHL> demo alu16          (or: demo adder -> adder8_nand, cpu16_program -> CPU)
  OHL> cpu console         (print CPU16 transcript/status)
  OHL> cpu bootdisk        (boot embedded basics-OS disk image)
  OHL> demo cpu16_xpus    (complete CPU16 + SCREEN16 + NPU4 + GPU4 + FPGA + TSU + QPU circuit)
  OHL> tsu preset          (load J=+1 Ising couplings)
  OHL> tsu run 64 4 64     (anneal 64 sweeps, beta_q4 4 -> 64)
  OHL> tsu state | energy | clear
  OHL> fpga lut 0x8888 | fpga exec 4
  OHL> fabric adder | fabric counter | fabric reset
  OHL> demo fpga_fabric  (one programmable LUT+FDCE fabric as full adder)
  OHL> cpu step <id> 4     (step CPU instructions)
  OHL> save
  ```

### View inside the Unit-PIE app

```bash
make sync-pie     # rebuilds WASM and copies web/ -> ~/Hello/Agentic_Unit_PIE/codebase/frontend/ohl/
```

Reload the Unit-PIE shell at `http://localhost:8001` and click the **chip icon**
("OHL hardware lab") in the left extensions bar. After editing any file in
`web/`, run `make sync-pie` again to refresh the PIE copy.

### Source map (lab root)

| Path | Purpose |
| --- | --- |
| `core/` | Signal, Component, Circuit/Wire, Scheduler, Clock, Debugger |
| `logic/` | NAND-derived gates, DFF/REG8, NAND-only 8-bit adder, compound hierarchy (`HALF_ADDER`..`ALU16`), `REG16`/`PC16`/`IR16`/`REGFILE4X16` |
| `core/compound.{h,c}` | Framework for hierarchical compound components |
| `cpu/cpu16.{h,c}` | OHL-16 CPU control unit (FETCH/DECODE/EXEC, TRAP vector) |
| `memory/` | `Ram16` (256×16), `Disk16` memory-mapped disk controller, boot/disk loader |
| `interconnect/` | `Bus16` (`SIG_Z` resolution), `AddrDecoder16` |
| `wasm/ohl_api.{h,c}` | Integer-handle C API shared by native tests and WASM |
| `web/` | Plain-JS browser UI (editor, dashboard, waveform, REPL, JSON) |
| `tests/` | Unit tests, golden traces, API tests |
| `experiments/m1_demo.c` | CLI signal-trace demo |

### Verify the shared software baseline (Stage 0 golden check)

```bash
./tests/os_golden.sh
```

Reassembles `disk.img`, compares its 16-bit word dumps against
`tests/golden/disk_words.txt`, and diffs the `./vm` session against
`tests/golden/os_session.txt`. Use this before and after every hardware stage.

See `README.md` for the architecture overview and `roadmap.md` for what comes
next (building OHL-16 memory/bus/CPU and booting `basics-OS` on it).
