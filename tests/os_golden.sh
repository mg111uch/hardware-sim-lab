#!/usr/bin/env bash
# Stage 4 golden check: rebuild guest-OS basics-OS disk image and VM session,
# diff against frozen reference outputs (software vs OHL hardware).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OS="$ROOT/basics-OS"
GOLDEN="$ROOT/tests/golden"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# Build basics-OS (vm + assembler) if needed
make -C "$OS" >/dev/null

# 1. Reassemble disk image into a temp file and compare to checked-in disk.img
(cd "$OS" && ./build/assembler "$TMP/disk.img" >/dev/null)
cmp "$OS/disk.img" "$TMP/disk.img"
echo "disk.img: byte-identical to reference"

# 2. Dump golden word values (little-endian 16-bit words)
python3 - "$TMP/disk.img" "$TMP/disk_words.txt" <<'PY'
import struct, sys
words = struct.unpack('<2048H', open(sys.argv[1], 'rb').read())
out = ["# OHL-16 golden disk words (little-endian 16-bit words)",
       "# Stage 4: assembled from kernel.asm + guest_os.asm, program.asm, hello_file.asm",
       "# Format: word_index: 4-hex-digit word"]
sections = [("boot sector (kernel + guest OS vector)", 0, 24),
            ("directory (block 1)", 128, 141),
            ("PROG (block 2)", 256, 260),
            ("TXT (block 3)", 384, 393)]
for name, a, b in sections:
    out.append(f"[{name}]")
    for i in range(a, b):
        out.append(f"{i:04d}: {words[i]:04X}")
open(sys.argv[2], 'w').write('\n'.join(out) + '\n')
PY
diff -u "$GOLDEN/disk_words.txt" "$TMP/disk_words.txt"
echo "disk words: OK"

# 3. Run reference OS session and diff transcript
printf 'help\nls\ncat prog\nrun prog\nrun txt\nexit\n' | (cd "$OS" && ./vm "$TMP/disk.img") > "$TMP/os_session.txt"
diff -u "$GOLDEN/os_session.txt" "$TMP/os_session.txt"
echo "OS session transcript: OK"

# 4. Stage 1 OHL-16 memory system reads the same disk image
make -C "$ROOT" build/stage1_disk_demo >/dev/null
(cd "$ROOT" && ./build/stage1_disk_demo) > "$TMP/stage1_demo.txt"
diff -u "$GOLDEN/stage1_demo.txt" "$TMP/stage1_demo.txt"
echo "Stage 1 OHL-16 disk load: OK"

# 5. Stage 2 compound ALU16 / register file / PC
make -C "$ROOT" build/stage2_alu_demo >/dev/null
(cd "$ROOT" && ./build/stage2_alu_demo) > "$TMP/stage2_demo.txt"
diff -u "$GOLDEN/stage2_demo.txt" "$TMP/stage2_demo.txt"
echo "Stage 2 ALU16/REGFILE/PC: OK"

# 6. Stage 3 OHL-16 CPU booting basics-OS
make -C "$ROOT" build/stage3_cpu_demo >/dev/null
(cd "$ROOT" && ./build/stage3_cpu_demo) > "$TMP/stage3_demo.txt"
diff -u "$GOLDEN/stage3_demo.txt" "$TMP/stage3_demo.txt"
echo "Stage 3 OHL-16 CPU OS boot: OK"

# 7. Booted OS displayed on SCREEN16 attached to CPU16
make -C "$ROOT" build/screen_demo >/dev/null
(cd "$ROOT" && ./build/screen_demo) > "$TMP/screen_demo.txt"
diff -u "$GOLDEN/os_session.txt" "$TMP/screen_demo.txt"
echo "SCREEN16 booted OS display: OK"

# 8. Differential: reference VM vs OHL CPU16 executing the same guest OS
printf 'help\nls\ncat prog\nrun prog\nrun txt\nexit\n' | (cd "$OS" && ./vm disk.img) > "$TMP/vm_os.txt"
(cd "$ROOT" && ./build/stage3_cpu_demo) | sed '/^--- instructions=/d' > "$TMP/ohl_os.txt"
diff -u "$TMP/vm_os.txt" "$TMP/ohl_os.txt"
echo "Stage 4 VM vs OHL guest-OS differential: OK"

# 9. Stage 5 multi-case differential (stdout, final registers, instruction count)
"$ROOT/tests/diff_vm_ohl.sh"
