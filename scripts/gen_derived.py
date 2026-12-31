#!/usr/bin/env python3
"""Regenerate all derived artifacts from basics-OS/disk.img.

Run from the lab root (or pass --root). Wired into Makefile and .artifacts.json
so header changes never silently leave stale embedded images or goldens.
"""
from __future__ import annotations

import argparse
import base64
import struct
from pathlib import Path


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(Path(__file__).resolve().parents[1]))
    args = ap.parse_args()
    root = Path(args.root)
    data = (root / "basics-OS/disk.img").read_bytes()
    assert len(data) == 4096, "disk.img must be 4096 bytes"

    # 1. Embedded disk image for native/WASM CPU16 boot
    lines = [
        "/* Embedded Stage 4 guest-OS disk image (4096 bytes = 2048 x 16-bit words).",
        " * Generated from basics-OS/disk.img by scripts/gen_derived.py. */",
        "#ifndef OHL_OS_DISK_BYTES_H", "#define OHL_OS_DISK_BYTES_H",
        "#include <stdint.h>", "", "static const uint8_t OHL_OS_DISK_BYTES[4096] = {",
    ]
    for i in range(0, len(data), 16):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 16])
                     + ("," if i + 16 < len(data) else ""))
    lines += ["};", "", "#endif"]
    (root / "cpu/os_disk_bytes.h").write_text("\n".join(lines) + "\n", encoding="utf-8")

    # 2. Base64 disk image for browser "Load disk.img"
    b64 = base64.b64encode(data).decode("ascii")
    (root / "web/os_disk.js").write_text(
        f'window.OHL_OS_DISK_B64 = "{b64}";\n', encoding="utf-8")

    # 3. Golden disk word dump (used by tests/os_golden.sh)
    words = struct.unpack("<2048H", data)
    out = ["# OHL-16 golden disk words (little-endian 16-bit words)",
           "# Stage 4: assembled from kernel.asm + guest_os.asm, program.asm, hello_file.asm",
           "# Format: word_index: 4-hex-digit word"]
    for name, a, b in [("boot sector (kernel + guest OS vector)", 0, 24),
                       ("directory (block 1)", 128, 141),
                       ("PROG (block 2)", 256, 260),
                       ("TXT (block 3)", 384, 393)]:
        out.append(f"[{name}]")
        for i in range(a, b):
            out.append(f"{i:04d}: {words[i]:04X}")
    (root / "tests/golden/disk_words.txt").write_text("\n".join(out) + "\n", encoding="utf-8")
    print("[gen_derived] refreshed cpu/os_disk_bytes.h, web/os_disk.js, tests/golden/disk_words.txt")


if __name__ == "__main__":
    main()
