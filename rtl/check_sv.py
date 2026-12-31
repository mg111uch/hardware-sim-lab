#!/usr/bin/env python3
"""Structural check for synthesizable SystemVerilog files (no HDL tool needed)."""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
files = sorted(ROOT.glob("*.sv"))
ok = True
for f in files:
    text = f.read_text(encoding="utf-8")
    checks = {
        "module": bool(re.search(r"\bmodule\s+\w+", text)),
        "endmodule": "endmodule" in text,
        "synthesizable_ff": (f.name.startswith("tb_") or
                             "always_ff" in text or "assign" in text or "always_comb" in text),
        "no_delay": not re.search(r"#\s*\d", text) or f.name.startswith("tb_"),
    }
    bad = [k for k, v in checks.items() if not v]
    print(f"{f.name}: {'OK' if not bad else 'FAIL ' + ','.join(bad)}")
    ok = ok and not bad
sys.exit(0 if ok else 1)
