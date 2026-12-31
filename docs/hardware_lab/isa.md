# OHL-16 Instruction Set Architecture (Stage 0 contract)

OHL-16 is the shared ISA contract between the **`basics-OS` C reference VM**
(`basics-OS/cpu/cpu.h`, `cpu/cpu.c`) and the **OHL hardware simulator**. Its
purpose is binary compatibility: the same `disk.img` and `.asm` programs must
run on both, with the C VM acting as the golden reference during hardware
development.

The earlier OHL-8 draft is superseded by this 16-bit specification; OHL's
existing 143-gate 8-bit NAND adder becomes the low byte of the 16-bit ALU.

## Machine state

| Element | Width / size | Notes |
| --- | --- | --- |
| Registers `R0..R3` | 16 bits each | 2-bit register field in instructions |
| `PC` | 16 bits | Index into 256-word memory |
| `zero_flag` | 1 bit | Set by `CMP` only (preserved across other ops) |
| `memory[256]` | 256 × 16 bits | Unified code + data + OS/user space |
| `running`, `process_running` | host VM control | `running` = machine on; `process_running` = child process active |

## Instruction encoding

```
 15 14 13 12 | 11 10  9  8 |  7  6  5  4  3  2  1  0
    opcode   |    reg      |        imm8 / addr8 / trap_code
```

- `opcode = (instruction >> 12) & 0x0F`
- `reg    = (instruction >> 8)  & 0x03`
- `val    = instruction & 0xFF` (unsigned 8-bit immediate, address or trap code)

## Opcodes (exact order from `basics-OS/cpu/cpu.h`)

| Opcode | Mnemonic | Form | Operation (exact C reference semantics) |
| --- | --- | --- | --- |
| 0 | `HALT` | `HALT` | `running = false` (in main `vm_run`; in child execution loops ends the process) |
| 1 | `LOAD` | `LOAD Rr, imm` | `R[r] = val` |
| 2 | `PRINT` | `PRINT Rr` | `printf("R%d = %d\n", r, R[r])` (debug output) |
| 3 | `ADD` | `ADD Rr, imm` | `R[r] = R[r] + val` (16-bit wraparound) |
| 4 | `SUB` | `SUB Rr, imm` | `R[r] = R[r] - val` (16-bit wraparound) |
| 5 | `CMP` | `CMP Rr, imm` | `zero_flag = (R[r] == val)` |
| 6 | `JZ` | `JZ addr` | If `zero_flag`, `PC = val` |
| 7 | `JMP` | `JMP addr` | `PC = val` |
| 8 | `TRAP` | `TRAP code` | Invoke OS syscall `val` (see below) |
| 9 | `MUL` | `MUL Rr, imm` | `R[r] = R[r] * val` (16-bit wraparound) |
| 10 | `DIV` | `DIV Rr, imm` | If `val != 0`, `R[r] = R[r] / val`; otherwise no change |

Notes for hardware implementers:
- Arithmetic sets **no flags** today; `zero_flag` is updated only by `CMP`.
- Instruction fetch in the reference `vm_run` is `memory[PC++]` with no PC
  bounds check — preserve this behavior during the reference-matching stages;
  hardware stages may add a bounds trap only after the differential harness
  exists.
- `MUL`/`DIV` will be implemented as sequential microcode (repeated
  add/subtract) rather than a combinational 16×16 array.

## Memory map and disk layout

`disk.img` is **4096 bytes = 2048 × 16-bit words** (little-endian), divided
into 16 blocks of 128 words:

| Block | Word range | Contents |
| --- | --- | --- |
| 0 | `0..127` | Boot sector / kernel (`kernel.asm`), loaded into VM memory at boot |
| 1 | `128..255` | FS directory: `memory[128]` = file count; then 4 words per file: `name_w1`, `name_w2`, `start_block`, `size` |
| 2..15 | `256..2047` | File data (`PROG` at block 2, `TXT` at block 3, `KERN` at block 0) |

VM memory is 256 words (`0..255`); blocks 2+ are read from the virtual disk
into memory `128..255` for user-program execution. Directory entries are
packed 4-character names (space-padded, e.g. `PROG` → `0x5052, 0x4F47`).

## TRAP (syscall) codes

| Code | Name | Current reference behavior (`traps/traps.c`) | Future OHL implementation |
| --- | --- | --- | --- |
| 0 | `TRAP_EXIT` | End child process if `process_running`, else stop VM | Guest OS exit / halt |
| 1 | `TRAP_PRINT_CHAR` | Print `(char)R0` to host stdout | Memory-mapped display/UART |
| 2 | `TRAP_READ_CHAR` | Read char from stdin into `R0` | Memory-mapped keyboard |
| 4 | `TRAP_EXEC` | Load `PROG` (R1=0) or `TXT` (R1=1) into `memory[128..255]`, run child | Guest loader + disk controller |
| 5 | `TRAP_LIST_FILES` | List directory on host stdout | Guest FS routine |
| 6 | `TRAP_CREATE_FILE` | Reserved (not yet implemented) | Guest FS routine |
| 7 | `TRAP_SHELL` | Enter `shell_loop()` (`os>` prompt: `HELP/LS/CAT/RUN/EXIT`) | Guest shell in disk image |

### Stage 4 guest OS + BIOS (implemented)

Boot sector word 127 holds the guest `SHELL` entry address; disk block 4 holds
NUL-terminated OS strings (2 ASCII chars per 16-bit word, 32-word slots).
`kernel.asm` + `guest_os.asm` implement `OS BOOTED!`, the `os>` shell, and
`HELP / LS / CAT / RUN / EXIT` as guest OHL-16 instructions. Both `basics-OS/vm`
and OHL `CPU16` provide only these device-level BIOS traps:

| Code | BIOS primitive | Registers |
| --- | --- | --- |
| 0 | `POWER_OFF` / child exit | — |
| 1, 8 | `PUT_CHAR` (display/UART) | `R0` = ASCII char |
| 2, 9 | `GET_CHAR` (keyboard) | `-> R0` = char (0 on EOF) |
| 3 | `RET` (pop guest CALL return PC) | — |
| 7 | `LOAD_GUEST_OS` (disk blocks 12..13 → RAM 0..255, jump to disk word 127) | — |
| 10 | `PUT_STR` (stream from disk blocks 4..11) | `R1` = string id |
| 11 | `DISK_READ` | `R1` = block, `R2` = offset `-> R0` |
| 12 | `EXEC_FILE` (load file → RAM 128..255, run child, restore guest code) | `R3` = file idx `-> R0` = size |
| 13 | `RUN_CHILD` (legacy execute RAM 128..255) | — |
| 14, 16 | `PUT_HEX` / `PUT_DEC` | `R0` = value |
| 15 | `CALL` (push return PC, jump to address in `R0`) | `R0` = guest address |
| 17 | `PUT_WORD_CHARS` (trim pad space) | `R0` = packed 2 chars |
| 18 | `NPU_LOAD_W` (INT4 weight row from disk) | `R1` = block, `R2` = offset |
| 19 | `NPU_LOAD_A` (INT4 activation row from disk) | `R1` = block, `R2` = offset |
| 20 | `NPU_EXEC` (4×4 INT4 matmul on NPU4) | — |
| 21 | `NPU_READ` (packed output row into R0) | `R3` = row |
| 22 | `PUT_XPU_ROW` (4 signed INT4 decimals) | `R0` = packed row |
| 27 | `XPU_SET_MODE` (select XPU target) | `R0` = 0 NPU4, 1 GPU4, 2 FPGA, 3 TSU |
| 28 | `FPGA_RUN` (exec programmed FPGA with `R2` data, print result to console/SCREEN16) | `R2` = data/address; `-> R0` result, `R1` 0/1 present |
| 30 | `PUT_XPU_HEADER` (disk string 26/28) | — |

## Golden reference (Stage 0 checkpoint)

- `tests/golden/os_session.txt` — exact `./vm disk.img` transcript for
  `HELP / LS / CAT PROG / RUN PROG / RUN TXT / EXIT` (`OS BOOTED!`, `R0 = 15`,
  `HI!`, `Shutting down MCS...`).
- `tests/golden/disk_words.txt` — assembled 16-bit word dumps for boot sector,
  directory, `PROG`, and `TXT`.
- `tests/os_golden.sh` — rebuilds `disk.img`, diffs word dumps and transcript,
  and confirms byte-identical disk output.

Run `./tests/os_golden.sh` from the lab root after any change to verify the
software baseline before comparing against OHL hardware.
