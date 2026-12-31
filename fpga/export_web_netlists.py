#!/usr/bin/env python3
"""Export small FPGASpec -> OHL netlists for the browser netlist demo."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "virtual_silicon"))
sys.path.insert(0, str(ROOT / "fpga"))

from vse.fpga.spec import FPGASpec  # noqa: E402
import vse_netlist as emit  # noqa: E402


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--quiet", action="store_true", help="one-line summary only")
    args = ap.parse_args(argv)
    spec = FPGASpec(noc_nodes=4)
    out = ROOT / "web" / "netlists"
    out.mkdir(parents=True, exist_ok=True)
    written = []
    for fn in (emit.emit_router, emit.emit_sram_bank):
        net, meta = fn(spec)
        net.write(out / meta["netlist"])
        written.append(meta["netlist"])
        if not args.quiet:
            print(f"wrote web/netlists/{meta['netlist']} "
                  f"({len(net._comps)} components, {len(net._wires)} wires)")
    if args.quiet:
        print(f"[web-netlists] wrote {len(written)} files -> {out}: {' '.join(written)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
