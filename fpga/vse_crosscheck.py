#!/usr/bin/env python3
"""Cross-check FPGASpec -> OHL netlists against VSE's vse/fpga models.

Runs the built OHL netlist simulator (build/fpga_netlist_sim) over the emitted
vse_sram_bank / vse_router / vse_pe netlists and compares:
  - SRAM: read/write/read-first data parity vs a reference RAM + SRAMSim cycles
  - router: busy/arrived sequence vs VSE NoCSim hop latency / RTL equations
  - PE: cycle-by-cycle acc_out/valid_out vs reference vse_pe pipeline model
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "virtual_silicon"))
sys.path.insert(0, str(ROOT / "fpga"))

from vse.fpga.spec import FPGASpec  # noqa: E402
from vse.fpga.sim import (ComputeArraySim, NoCSim, PipelineSim,  # noqa: E402
                          SRAMSim)
from vse.fpga.validate import validate_fpga  # noqa: E402
from vse.workload import HardwareConfig  # noqa: E402
import vse_netlist as emit  # noqa: E402

CLI = ROOT / "build" / "fpga_netlist_sim"
OUT = ROOT / "build" / "netlist"


class Script:
    def __init__(self):
        self.lines: list[str] = []
        self.gets: list[tuple[str, int]] = []

    def set(self, ref, bit):
        self.lines.append(f"SET {ref[0]} {ref[1]} {bit}")

    def set_bus(self, refs, value):
        for i, ref in enumerate(refs):
            self.set(ref, "1" if (value >> i) & 1 else "0")

    def step(self, n=1):
        self.lines.append(f"STEP {n}")

    def get(self, ref):
        self.gets.append(ref)
        self.lines.append(f"GET {ref[0]} {ref[1]}")

    def get_bus(self, refs):
        for ref in refs:
            self.get(ref)


def run_script(net_path: Path, script: Script) -> tuple[list[str], int]:
    script.lines.append("CYCLES")
    script_path = net_path.with_suffix(".script")
    script_path.write_text("\n".join(script.lines) + "\n", encoding="utf-8")
    proc = subprocess.run([str(CLI), str(net_path), str(script_path)],
                          capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"simulator failed for {net_path.name}: {proc.stderr}")
    vals = [line.split()[3] for line in proc.stdout.splitlines()
            if line.startswith("RESULT ")]
    cycles = 0
    for line in proc.stdout.splitlines():
        if line.startswith("CYCLES "):
            cycles = int(line.split()[1])
    if len(vals) != len(script.gets):
        raise RuntimeError(f"expected {len(script.gets)} results, got {len(vals)}")
    return vals, cycles


def bits_to_int(vals):
    out = 0
    for i, v in enumerate(vals):
        if v == "1":
            out |= (1 << i)
        elif v != "0":
            return None
    return out


def ensure_emitted():
    metas = {}
    for fn in (emit.emit_sram_bank, emit.emit_router, emit.emit_pe):
        net, meta = fn(FPGASpec())
        net.write(OUT / meta["netlist"])
        metas[meta["module"]] = (net, meta)
    return metas


def check_sram(spec):
    net, meta = emit.emit_sram_bank(spec)
    path = OUT / meta["netlist"]
    net.write(path)
    width = meta["params"]["width"]
    addr_bits = meta["params"]["addr_bits"]
    sc = Script()
    ce, we = meta["inputs"]["ce"][0], meta["inputs"]["we"][0]
    addr, din = meta["inputs"]["addr"], meta["inputs"]["din"]
    dout = meta["outputs"]["dout"]
    values = [(0x12, 0xDEADBEEF), (3, 0x00000000), (255, 0xCAFEBABE)]
    slot = {}
    for a, v in values:
        sc.set(ce, "1"); sc.set(we, "1")
        sc.set_bus(addr, a); sc.set_bus(din, v)
        sc.step(1)
        slot[a] = v
        sc.set(we, "0")
        sc.set_bus(addr, a)
        sc.step(1)
        sc.get_bus(dout)
    got, cycles = run_script(path, sc)
    ok = True
    for i, (a, v) in enumerate(values):
        chunk = got[i * width:(i + 1) * width]
        ok = ok and (bits_to_int(chunk) == v)
    cycles_ok = SRAMSim(spec).access(0, 1) == 1
    return ok and cycles_ok, {"values": len(values), "cycles_ok": cycles_ok,
                              "ohl_cycles": cycles}


class _PeRef:
    def __init__(self, spec):
        self.aw, self.dw, self.acc = (spec.activation_bits, spec.weight_bits,
                                      spec.accumulator_bits)
        self.depth = spec.pipeline_depth
        self.mask = (1 << self.acc) - 1
        self.acc_reg = 0
        self.pipe = [0] * max(0, self.depth)
        self.vpipe = [0] * max(0, self.depth)

    @staticmethod
    def _signed(v, bits):
        return v - (1 << bits) if v & (1 << (bits - 1)) else v

    def step(self, rst_n, en, a_bits, w_bits):
        a = self._signed(a_bits, self.aw)
        w = self._signed(w_bits, self.dw)
        if not rst_n:
            self.acc_reg = 0
            self.pipe = [0] * self.depth
            self.vpipe = [0] * self.depth
        elif en:
            val = (self.acc_reg + a * w) & self.mask
            old_pipe, old_v = list(self.pipe), list(self.vpipe)
            self.acc_reg = val
            if self.depth > 0:
                self.pipe[0] = val
                self.vpipe[0] = 1
                for k in range(1, self.depth):
                    self.pipe[k] = old_pipe[k - 1]
                    self.vpipe[k] = old_v[k - 1]
        if self.depth <= 0:
            return ((a * w) & self.mask), (1 if en else 0)
        return self.pipe[-1], self.vpipe[-1]


def check_pe(spec):
    net, meta = emit.emit_pe(spec)
    path = OUT / meta["netlist"]
    net.write(path)
    ref = _PeRef(spec)
    sc = Script()
    rst_n = meta["inputs"]["rst_n"][0]
    en = meta["inputs"]["en"][0]
    a_refs, w_refs = meta["inputs"]["a_in"], meta["inputs"]["w_in"]
    outs = meta["outputs"]["acc_out"]
    valid = meta["outputs"]["valid_out"]
    cycles = [
        (0, 0, 0, 0),                    # reset
        (1, 1, 100, 3),
        (1, 1, -50, 7),
        (1, 1, 7, -8),
        (1, 0, 9, 9),                    # hold when en=0
        (1, 1, -32768, -8),
        (1, 1, 32767, 7),
        (0, 0, 123, 4),                  # reset clears pipeline
    ]
    expected = []
    for rst, en_v, a_v, w_v in cycles:
        ab = a_v & ((1 << spec.activation_bits) - 1)
        wb = w_v & ((1 << spec.weight_bits) - 1)
        sc.set(rst_n, str(rst))
        sc.set(en, str(en_v))
        sc.set_bus(a_refs, ab)
        sc.set_bus(w_refs, wb)
        sc.step(1)
        sc.get_bus(outs)
        sc.get(valid)
        expected.append(ref.step(rst, en_v, ab, wb))
    got, ohl_cycles = run_script(path, sc)
    ok = True
    for idx, (exp_acc, exp_v) in enumerate(expected):
        chunk = got[idx * (len(outs) + 1):idx * (len(outs) + 1) + len(outs)]
        got_v = got[idx * (len(outs) + 1) + len(outs)]
        if bits_to_int(chunk) != exp_acc or got_v != str(exp_v):
            ok = False
            print(f"PE mismatch cycle {idx}: got acc={bits_to_int(chunk)} v={got_v} "
                  f"expected acc={exp_acc} v={exp_v}")
    return ok, {"cycles": len(cycles), "ohl_cycles": ohl_cycles}


def check_router(spec):
    net, meta = emit.emit_router(spec)
    path = OUT / meta["netlist"]
    net.write(path)
    hop_cycles = meta["params"]["hop_cycles"]
    noc = NoCSim(spec)
    ok = True
    checked = 0
    pairs = [(0, 0), (0, 2), (1, 3), (2, 0), (3, 1)]
    for src, dst in pairs:
        sc = Script()
        rst_n = meta["inputs"]["rst_n"][0]
        send = meta["inputs"]["send_en"][0]
        src_refs, dst_refs = meta["inputs"]["src"], meta["inputs"]["dst"]
        busy, arrived = meta["outputs"]["busy"], meta["outputs"]["arrived"]
        sc.set(rst_n, "0"); sc.set(send, "0")
        sc.set_bus(src_refs, src); sc.set_bus(dst_refs, dst)
        sc.step(1)                      # sync clear
        sc.set(rst_n, "1")
        sc.step(1)                      # idle
        target = noc.hops(src, dst) * hop_cycles
        expected = [(0, 1 if target == 0 else 0)]
        sc.get(busy); sc.get(arrived)
        sc.set(send, "1"); sc.step(1); sc.set(send, "0")
        cnt = target
        expected.append((1 if cnt > 0 else 0, 1 if cnt == target else 0))
        sc.get(busy); sc.get(arrived)
        for _ in range(min(target + 2, 12)):
            sc.step(1)
            cnt = max(0, cnt - 1) if cnt > 0 else 0
            expected.append((1 if cnt > 0 else 0, 1 if cnt == target else 0))
            sc.get(busy); sc.get(arrived)
        vals, ohl_cycles = run_script(path, sc)
        got = [(int(vals[i * 2]), int(vals[i * 2 + 1]))
               for i in range(len(expected))]
        if got != expected:
            ok = False
            print(f"router mismatch {src}->{dst}: got {got} expected {expected}")
        # busy latency must equal VSE NoCSim transfer latency
        busy_cycles = sum(1 for b, _ in got if b == 1)
        if busy_cycles != noc.transfer(src, dst)["latency_cycles"]:
            ok = False
            print(f"router latency mismatch {src}->{dst}: {busy_cycles} vs "
                  f"{noc.transfer(src, dst)['latency_cycles']}")
        checked += 1
    return ok, {"pairs": checked, "last_ohl_cycles": ohl_cycles}


def _idle_top(sc: Script, meta: dict):
    """Drive every top-level input to a quiet default (rst_n=0, run=0)."""
    inp = meta["inputs"]
    sc.set(inp["rst_n"][0], "0")
    sc.set(inp["run"][0], "0")
    for refs in inp["act_in"]:
        sc.set_bus(refs, 0)
    for refs in inp["wt_in"]:
        sc.set_bus(refs, 0)
    for bank in inp["sram"]:
        sc.set(bank["ce"][0], "0")
        sc.set(bank["we"][0], "0")
        sc.set_bus(bank["addr"], 0)
        sc.set_bus(bank["din"], 0)
    sc.set(inp["router_send_en"][0], "0")
    sc.set_bus(inp["router_src"], 0)
    sc.set_bus(inp["router_dst"], 0)


def check_soc(spec):
    net, meta = emit.emit_soc_top(spec)
    path = OUT / meta["netlist"]
    net.write(path)
    inp, out = meta["inputs"], meta["outputs"]
    N, depth = 3, spec.pipeline_depth
    aw, dw, accw = (meta["params"]["activation_bits"],
                    meta["params"]["weight_bits"],
                    meta["params"]["accumulator_bits"])
    pairs = [[(100 + p, 3), (-50 - p, 7), (7, -8)]
             for p in range(meta["params"]["num_pes"])]
    refs = [_PeRef(spec) for _ in range(meta["params"]["num_pes"])]
    sc = Script()
    _idle_top(sc, meta)
    expected_chars: list[str] = []
    last_acc = [0] * len(refs)
    # reset cycle, N data cycles, then depth drain cycles (matches pipeline)
    cyc_inputs = [(0, 0)]
    cyc_inputs += [(1, 1)] * N
    cyc_inputs += [(1, 1)] * depth
    # reset cycle, N data cycles, then depth drain cycles (matches pipeline)
    for ci, (rst, run_v) in enumerate(cyc_inputs):
        sc.set(inp["rst_n"][0], str(rst))
        sc.set(inp["run"][0], str(run_v))
        vals_this = []
        for p, ref in enumerate(refs):
            if rst and run_v and 1 <= ci <= N:
                a_v, w_v = pairs[p][ci - 1]
            else:
                a_v, w_v = 0, 0
            a_bits = a_v & ((1 << aw) - 1)
            w_bits = w_v & ((1 << dw) - 1)
            sc.set_bus(inp["act_in"][p], a_bits)
            sc.set_bus(inp["wt_in"][p], w_bits)
            acc, valid = ref.step(rst, run_v, a_bits, w_bits)
            vals_this.append((acc, valid))
            last_acc[p] = acc
        sc.step(1)
        sc.get(out["done"])
        expected_chars.append("1" if all(v for _, v in vals_this) else "0")
        for p, (_, valid) in enumerate(vals_this):
            sc.get(out["valid_out"][p])
            expected_chars.append(str(valid))
    for p in range(len(refs)):
        sc.get_bus(out["acc_out"][p])
        expected_chars.extend(str((last_acc[p] >> b) & 1) for b in range(accw))
    got_chars, ohl_cycles = run_script(path, sc)
    pe_ok = got_chars == expected_chars
    if not pe_ok:
        for i, (g, e) in enumerate(zip(got_chars, expected_chars)):
            if g != e:
                print(f"soc PE output mismatch at #{i}: got {g} expected {e}")
                break
    rate = spec.pe_throughput_macs_per_cycle
    vse_compute = ComputeArraySim(spec).run_macs(rate * N)
    vse_pipeline = PipelineSim(spec).run(N)
    expected_post_reset = vse_compute["cycles"]
    cycles_ok = (ohl_cycles - 1 == expected_post_reset and
                 vse_pipeline["cycles"] == expected_post_reset)
    if not cycles_ok:
        print(f"soc cycle mismatch: ohl={ohl_cycles - 1} "
              f"vse_compute={expected_post_reset} vse_pipe={vse_pipeline['cycles']}")

    # VSE validate_fpga sanity on the same parameter family
    cfg = HardwareConfig(
        num_pes=spec.num_pes, macs_per_pe_per_cycle=spec.macs_per_pe,
        pipeline_latency=spec.pipeline_depth, banks=spec.sram_banks,
        noc_nodes=max(4, spec.noc_nodes), noc_per_hop_cycles=spec.noc_per_hop_cycles,
        frequency_hz=spec.frequency_hz)
    val = validate_fpga(cfg, weight_bits=spec.weight_bits,
                        activation_bits=spec.activation_bits,
                        frac_bits=spec.frac_bits, macs=rate * 16,
                        banks=spec.sram_banks)
    validate_ok = val.all_passed

    # Top-level SRAM distinct-bank concurrency vs same-bank conflict cycles
    banks = meta["params"]["sram_banks"]
    width = meta["params"]["sram_word_bits"]
    sc_s = Script()
    _idle_top(sc_s, meta)
    sc_s.step(1)  # reset
    for t in range(8):
        for b in range(banks):
            bk = inp["sram"][b]
            sc_s.set(bk["ce"][0], "1"); sc_s.set(bk["we"][0], "1")
            sc_s.set_bus(bk["addr"], t)
            sc_s.set_bus(bk["din"], ((b + 1) << 8) | (t + 0x10))
        sc_s.step(1)
    for t in range(8):
        for b in range(banks):
            bk = inp["sram"][b]
            sc_s.set(bk["we"][0], "0")
            sc_s.set_bus(bk["addr"], t)
        sc_s.step(1)
        for b in range(banks):
            sc_s.get_bus(out["sram_dout"][b])
    sram_got, sram_ohl_cycles = run_script(path, sc_s)
    sram_ok = True
    for t in range(8):
        for b in range(banks):
            idx = (t * banks + b) * width
            exp_val = ((b + 1) << 8) | (t + 0x10)
            if bits_to_int(sram_got[idx:idx + width]) != exp_val:
                sram_ok = False
    distinct_cycles = SRAMSim(spec).parallel_access([(b, 8) for b in range(banks)])["cycles"]
    sc_c = Script()
    _idle_top(sc_c, meta)
    sc_c.step(1)
    for t in range(8 * banks):
        bk = inp["sram"][0]
        sc_c.set(bk["ce"][0], "1"); sc_c.set(bk["we"][0], "1")
        sc_c.set_bus(bk["addr"], t)
        sc_c.set_bus(bk["din"], t)
        sc_c.step(1)
    _, conflict_ohl_cycles = run_script(path, sc_c)
    sram_conflict_cycles = SRAMSim(spec).parallel_access([(0, 8)] * banks)["cycles"]
    # distinct measure excludes reset and 8 read cycles; conflict excludes reset
    distinct_ohl = sram_ohl_cycles - 1 - 8
    conflict_ohl = conflict_ohl_cycles - 1
    sram_cycles_ok = (distinct_ohl == distinct_cycles and
                      conflict_ohl == sram_conflict_cycles and
                      sram_ohl_cycles == 17 and conflict_ohl_cycles == 1 + 8 * banks)

    # Top-level router latency for src=0 -> dst=2
    sc_r = Script()
    _idle_top(sc_r, meta)
    # set src=0,dst=2 before reset/idle checks
    sc_r.set_bus(inp["router_src"], 0)
    sc_r.set_bus(inp["router_dst"], 2)
    sc_r.step(1)  # reset with rst_n=0
    sc_r.set(inp["rst_n"][0], "1")
    sc_r.step(1)
    sc_r.get(out["router_busy"]); sc_r.get(out["router_arrived"])
    sc_r.set(inp["router_send_en"][0], "1")
    sc_r.step(1)
    sc_r.set(inp["router_send_en"][0], "0")
    sc_r.get(out["router_busy"]); sc_r.get(out["router_arrived"])
    for _ in range(10):
        sc_r.step(1)
        sc_r.get(out["router_busy"]); sc_r.get(out["router_arrived"])
    rvals, r_cycles = run_script(path, sc_r)
    r_got = [(int(rvals[i * 2]), int(rvals[i * 2 + 1]))
             for i in range(len(rvals) // 2)]
    target = NoCSim(spec).hops(0, 2) * spec.noc_per_hop_cycles
    r_expected = [(0, 1 if target == 0 else 0)]
    cnt = target
    r_expected.append((1 if cnt > 0 else 0, 1 if cnt == target else 0))
    for _ in range(10):
        cnt = max(0, cnt - 1) if cnt > 0 else 0
        r_expected.append((1 if cnt > 0 else 0, 1 if cnt == target else 0))
    router_ok = r_got == r_expected
    if not router_ok:
        print(f"soc router mismatch: got {r_got} expected {r_expected}")
    busy_cycles = sum(b for b, _ in r_got)
    vse_latency = NoCSim(spec).transfer(0, 2)["latency_cycles"]
    router_ok = router_ok and busy_cycles == vse_latency
    if busy_cycles != vse_latency:
        print(f"soc router latency mismatch: {busy_cycles} vs {vse_latency}")

    all_ok = pe_ok and cycles_ok and validate_ok and sram_ok and sram_cycles_ok and router_ok
    info = {
        "ohl_total_cycles_pe_test": ohl_cycles,
        "ohl_post_reset_cycles": ohl_cycles - 1,
        "vse_compute_array_cycles": expected_post_reset,
        "vse_pipeline_cycles": vse_pipeline["cycles"],
        "validate_fpga_passed": validate_ok,
        "sram_data_ok": sram_ok,
        "sram_distinct_cycles_vse": distinct_cycles,
        "sram_distinct_cycles_ohl": distinct_ohl,
        "sram_conflict_cycles_vse": sram_conflict_cycles,
        "sram_conflict_cycles_ohl": conflict_ohl,
        "sram_distinct_ohl_total": sram_ohl_cycles,
        "sram_conflict_ohl_total": conflict_ohl_cycles,
        "sram_cycles_ok": sram_cycles_ok,
        "router_busy_cycles": busy_cycles,
        "vse_router_latency": vse_latency,
        "router_ok": router_ok,
        "router_ohl_cycles": r_cycles,
    }
    return all_ok, info


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--quiet", action="store_true", help="one-line summary only")
    args = ap.parse_args(argv)
    OUT.mkdir(parents=True, exist_ok=True)
    if not CLI.exists():
        subprocess.run(["make", "build/fpga_netlist_sim"], cwd=ROOT, check=True,
                       stdout=subprocess.DEVNULL)
    spec = FPGASpec()
    # seed metadata used by router reference helper
    ensure_emitted()
    results = {}
    ok_s, info_s = check_sram(spec)
    results["sram"] = {"ok": ok_s, **info_s}
    ok_r, info_r = check_router(spec)
    results["router"] = {"ok": ok_r, **info_r}
    ok_p, info_p = check_pe(spec)
    results["pe"] = {"ok": ok_p, **info_p}
    ok_p0, info_p0 = check_pe(FPGASpec(pipeline_depth=0))
    results["pe_depth0"] = {"ok": ok_p0, **info_p0}
    # regenerate the default netlists after the depth-0 check
    ensure_emitted()
    soc_spec = FPGASpec(noc_nodes=4)
    ok_soc, info_soc = check_soc(soc_spec)
    results["soc_top"] = {"ok": ok_soc, **info_soc}
    all_ok = ok_s and ok_r and ok_p and ok_p0 and ok_soc
    summary = {"spec": spec.label(), "all_ok": all_ok, "checks": results}
    (OUT / "crosscheck.json").write_text(json.dumps(summary, indent=2) + "\n",
                                         encoding="utf-8")
    if args.quiet:
        ok_n = sum(1 for v in results.values() if v.get("ok"))
        print(f"[crosscheck] all_ok={summary['all_ok']} checks={ok_n}/{len(results)} "
              f"spec={spec.label()} -> {OUT / 'crosscheck.json'}")
    else:
        print(json.dumps(summary, indent=2))
    return 0 if summary["all_ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
