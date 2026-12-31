#!/usr/bin/env python3
"""FPGASpec -> OHL netlist emitter (VSE Phase 8 integration, no external libs).

Lowers the three VSE FPGA prototype modules onto OHL's own FPGA primitives:
  - vse_sram_bank -> single OHL BRAM (addr_bits x word_bits, read-first)
  - vse_router    -> LUT4 + FDCE netlist (hop target LUTs + count FSM)
  - vse_pe        -> LUT4 + FULL_ADDER + FDCE netlist (signed MAC + pipeline)

The generated .net files are loaded/simulated by build/fpga_netlist_sim.
VSE's `vse/fpga/sim.py` stays an analytical model; this emitter gives real
4-state gate-level simulation on OHL primitives without iverilog/verilator.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "virtual_silicon"))

from netlist_ir import Netlist, Ref  # noqa: E402
from vse.fpga.spec import FPGASpec  # noqa: E402


def _clog2(n: int) -> int:
    return max(1, (n - 1).bit_length()) if n > 1 else 1


def _noc_hops(spec: FPGASpec, src: int, dst: int) -> int:
    """Match vse/fpga/sim.py NoCSim.hops (ring shorter arc / mesh manhattan)."""
    n = spec.noc_nodes
    if n <= 1 or src == dst:
        return 0
    if spec.noc_topology == "ring":
        diff = abs(src - dst)
        return min(diff, n - diff)
    cols = 1
    while cols * cols < n:
        cols += 1
    r1, c1 = src // cols, src % cols
    r2, c2 = dst // cols, dst % cols
    return abs(r1 - r2) + abs(c1 - c2)


def emit_sram_bank(spec: FPGASpec, name: str = "vse_sram_bank"):
    words = spec.sram_words_per_bank
    width = spec.sram_word_bits
    addr_bits = _clog2(words)
    net = Netlist(name)
    ce = net.add_bus_input("ce", 1)[0]
    we = net.add_bus_input("we", 1)[0]
    addr = net.add_bus_input("addr", addr_bits)
    din = net.add_bus_input("din", width)
    net.comp("u_sram", "BRAM", addr_bits, width)
    for i in range(addr_bits):
        net.wire(addr[i], ("u_sram", i))
    for i in range(width):
        net.wire(din[i], ("u_sram", addr_bits + i))
    net.wire(we, ("u_sram", addr_bits + width))
    net.wire(ce, ("u_sram", addr_bits + width + 1))
    dout = net.add_bus_output("dout", width, [("u_sram", i) for i in range(width)])
    meta = {
        "module": name, "netlist": f"{name}.net",
        "inputs": {"ce": [ce], "we": [we], "addr": addr, "din": din},
        "outputs": {"dout": dout},
        "params": {"addr_bits": addr_bits, "width": width},
    }
    return net, meta


def emit_router(spec: FPGASpec, name: str = "vse_router"):
    nodes = spec.noc_nodes
    hop_cycles = spec.noc_per_hop_cycles
    node_bits = _clog2(nodes)
    max_hops = max((_noc_hops(spec, s, d) for s in range(nodes)
                    for d in range(nodes)), default=0)
    max_target = max_hops * hop_cycles
    count_bits = max(1, max_target.bit_length())

    net = Netlist(name)
    rst_n = net.add_bus_input("rst_n", 1)[0]
    send_en = net.add_bus_input("send_en", 1)[0]
    src = net.add_bus_input("src", node_bits)
    dst = net.add_bus_input("dst", node_bits)

    # Combinational target = hops(src,dst) * HOP_CYCLES per output bit.
    all_bits = src + dst
    n_assign = 1 << len(all_bits)
    targets = [0] * n_assign
    for idx in range(n_assign):
        s_val = sum(((idx >> i) & 1) << i for i in range(node_bits))
        d_val = sum(((idx >> (node_bits + i)) & 1) << i for i in range(node_bits))
        s_eff = s_val % nodes if nodes > 0 else 0
        d_eff = d_val % nodes if nodes > 0 else 0
        targets[idx] = _noc_hops(spec, s_eff, d_eff) * hop_cycles
    tgt_bits = []
    for b in range(count_bits):
        table = [(val >> b) & 1 for val in targets]
        tgt_bits.append(net.add_lut_fn(f"tgt_bit{b}", all_bits, table))

    # Counter registers (FDCE) declared before their feedback logic.
    cnt_bits = []
    for i in range(count_bits):
        net.comp(f"cnt_{i}", "FDCE")
        cnt_bits.append((f"cnt_{i}", 0))

    zero_table = [1 if idx == 0 else 0 for idx in range(1 << count_bits)]
    is_zero = net.add_lut_fn("cnt_zero", cnt_bits, zero_table)
    not_zero = net.add_not("cnt_busy", is_zero)

    # decrementer: count - 1 using borrow chain (borrow-in = 1)
    dec = []
    borrow: Ref = net.const(1)
    for i in range(count_bits):
        diff = net.add_lut(f"dec_diff{i}", [cnt_bits[i], borrow],
                           lambda a, b: a ^ b)
        borrow = net.add_lut(f"dec_brw{i}", [cnt_bits[i], borrow],
                             lambda a, b: (1 - a) & b)
        dec.append(diff)

    # next = send_en && count==0 ? target : (count>0 ? count-1 : 0)
    en_zero = net.add_lut("load_en", [send_en, is_zero], lambda s, z: s & z)
    nxt = []
    for i in range(count_bits):
        active = net.add_mux(f"next_active{i}", net.const(0), dec[i], not_zero)
        nxt.append(net.add_mux(f"next_cnt{i}", active, tgt_bits[i], en_zero))

    rst = net.add_not("rst_active", rst_n)
    for i in range(count_bits):
        net.wire(nxt[i], (f"cnt_{i}", 0))   # D
        net.wire(net.const(1), (f"cnt_{i}", 1))  # CE
        net.wire(rst, (f"cnt_{i}", 2))            # CLR

    # arrived = (count == target)
    eq_bits = [net.add_lut(f"eq{i}", [cnt_bits[i], tgt_bits[i]],
                           lambda a, b: 1 - (a ^ b))
               for i in range(count_bits)]
    arrived = net.add_and_tree("arrived", eq_bits)
    busy_out = net.add_bus_output("busy", 1, [not_zero])[0]
    arrived_out = net.add_bus_output("arrived", 1, [arrived])[0]
    meta = {
        "module": name, "netlist": f"{name}.net",
        "inputs": {"rst_n": [rst_n], "send_en": [send_en], "src": src, "dst": dst},
        "outputs": {"busy": busy_out, "arrived": arrived_out},
        "params": {"nodes": nodes, "node_bits": node_bits,
                   "hop_cycles": hop_cycles, "count_bits": count_bits},
    }
    return net, meta


def _signed_mul(net: Netlist, prefix: str, a_bits: list[Ref],
                w_bits: list[Ref], p_width: int) -> list[Ref]:
    """Two's-complement signed multiply mod 2^p_width (array + corrections)."""
    aw, dw = len(a_bits), len(w_bits)
    if p_width != aw + dw:
        raise ValueError("product width must be activation_bits + weight_bits")
    rows = []
    for r in range(dw):
        row = []
        for p in range(p_width):
            ai = p - r
            if 0 <= ai < aw:
                row.append(net.add_and(f"{prefix}_pp{r}_{p}", a_bits[ai], w_bits[r]))
            else:
                row.append(net.const(0))
        rows.append(row)
    acc = rows[0]
    for r in range(1, dw):
        acc, _ = net.add_ripple_add(f"{prefix}_add{r}", acc, rows[r],
                                    net.const(0), p_width)
    # signed corrections: subtract a*2^dw if w_sign, subtract w*2^aw if a_sign
    w_sign, a_sign = w_bits[dw - 1], a_bits[aw - 1]
    c1, c2 = [], []
    for p in range(p_width):
        if dw <= p < dw + aw:
            c1.append(net.add_and(f"{prefix}_c1_{p}", a_bits[p - dw], w_sign))
        else:
            c1.append(net.const(0))
        if aw <= p < aw + dw:
            c2.append(net.add_and(f"{prefix}_c2_{p}", w_bits[p - aw], a_sign))
        else:
            c2.append(net.const(0))
    inv1 = [net.add_not(f"{prefix}_inv1_{p}", c1[p]) for p in range(p_width)]
    acc, _ = net.add_ripple_add(f"{prefix}_sub1", acc, inv1, net.const(1), p_width)
    inv2 = [net.add_not(f"{prefix}_inv2_{p}", c2[p]) for p in range(p_width)]
    acc, _ = net.add_ripple_add(f"{prefix}_sub2", acc, inv2, net.const(1), p_width)
    return acc


def emit_pe(spec: FPGASpec, name: str = "vse_pe"):
    aw, dw, accw = spec.activation_bits, spec.weight_bits, spec.accumulator_bits
    depth = spec.pipeline_depth
    net = Netlist(name)
    rst_n = net.add_bus_input("rst_n", 1)[0]
    en = net.add_bus_input("en", 1)[0]
    a_bits = net.add_bus_input("a_in", aw)
    w_bits = net.add_bus_input("w_in", dw)

    prod = _signed_mul(net, "mul", a_bits, w_bits, aw + dw)
    if accw >= len(prod):
        prod_ext = prod + [prod[-1]] * (accw - len(prod))
    else:
        prod_ext = prod[:accw]

    if depth <= 0:
        acc_out_refs = prod_ext
        valid_ref = en
    else:
        # accumulator register feedback
        for i in range(accw):
            net.comp(f"acc_reg_{i}", "FDCE")
        acc_reg = [(f"acc_reg_{i}", 0) for i in range(accw)]
        sums, _ = net.add_ripple_add("mac_add", acc_reg, prod_ext,
                                     net.const(0), accw)
        not_rst = net.add_not("rst_active", rst_n)
        for i in range(accw):
            net.wire(sums[i], (f"acc_reg_{i}", 0))
            net.wire(en, (f"acc_reg_{i}", 1))
            net.wire(not_rst, (f"acc_reg_{i}", 2))
        # pipeline stages: stage0 gets sums, later stages shift
        prev = sums
        for k in range(depth):
            for i in range(accw):
                cname = f"acc_pipe_{k}_{i}"
                net.comp(cname, "FDCE")
                net.wire(prev[i], (cname, 0))
                net.wire(en, (cname, 1))
                net.wire(not_rst, (cname, 2))
            prev = [(f"acc_pipe_{k}_{i}", 0) for i in range(accw)]
        acc_out_refs = prev
        # valid pipeline: valid_pipe[0] = 1 when en; shift down
        prev_v: Ref = net.const(1)
        for k in range(depth):
            cname = f"valid_pipe_{k}"
            net.comp(cname, "FDCE")
            net.wire(prev_v, (cname, 0))
            net.wire(en, (cname, 1))
            net.wire(not_rst, (cname, 2))
            prev_v = (cname, 0)
        valid_ref = prev_v

    acc_out = net.add_bus_output("acc_out", accw, acc_out_refs)
    valid_out = net.add_bus_output("valid_out", 1, [valid_ref])[0]
    meta = {
        "module": name, "netlist": f"{name}.net",
        "inputs": {"rst_n": [rst_n], "en": [en], "a_in": a_bits, "w_in": w_bits},
        "outputs": {"acc_out": acc_out, "valid_out": valid_out},
        "params": {"activation_bits": aw, "weight_bits": dw,
                   "accumulator_bits": accw, "pipeline_depth": depth},
    }
    return net, meta


def emit_soc_top(spec: FPGASpec, name: str = "vse_soc_top"):
    """Flatten VSE's prototype SoC onto OHL primitives.

    Follows vse/fpga/rtl.py generate_top (NUM_PES PEs, done = AND valid) and
    additionally exposes SRAM-bank and router ports so the full chip can be
    exercised bank-conflict / hop-latency style without hidden tie-offs. """
    net = Netlist(name)
    aw, dw, accw = spec.activation_bits, spec.weight_bits, spec.accumulator_bits
    addr_bits = _clog2(spec.sram_words_per_bank)
    width = spec.sram_word_bits
    node_bits = _clog2(spec.noc_nodes)

    rst_n = net.add_bus_input("rst_n", 1)[0]
    run = net.add_bus_input("run", 1)[0]
    act_in = [net.add_bus_input(f"act_in_{p}", aw) for p in range(spec.num_pes)]
    wt_in = [net.add_bus_input(f"wt_in_{p}", dw) for p in range(spec.num_pes)]
    sram_ce = [net.add_bus_input(f"sram_ce_{b}", 1)[0]
               for b in range(spec.sram_banks)]
    sram_we = [net.add_bus_input(f"sram_we_{b}", 1)[0]
               for b in range(spec.sram_banks)]
    sram_addr = [net.add_bus_input(f"sram_addr_{b}", addr_bits)
                 for b in range(spec.sram_banks)]
    sram_din = [net.add_bus_input(f"sram_din_{b}", width)
                for b in range(spec.sram_banks)]
    router_send = net.add_bus_input("router_send_en", 1)[0]
    router_src = net.add_bus_input("router_src", node_bits)
    router_dst = net.add_bus_input("router_dst", node_bits)

    def _ref_name(ref):
        return ref[0] if isinstance(ref, tuple) else ref[0][0]

    acc_out, valid_out, pe_valid_internal = [], [], []
    for p in range(spec.num_pes):
        sub, smeta = emit_pe(spec, name=f"pe_{p}")
        pref = f"pe{p}_"
        net.merge(sub, pref)
        net.wire(rst_n, (pref + _ref_name(smeta["inputs"]["rst_n"][0]), 0))
        net.wire(run, (pref + _ref_name(smeta["inputs"]["en"][0]), 0))
        for i, r in enumerate(smeta["inputs"]["a_in"]):
            net.wire(act_in[p][i], (pref + r[0], r[1]))
        for i, r in enumerate(smeta["inputs"]["w_in"]):
            net.wire(wt_in[p][i], (pref + r[0], r[1]))
        pe_acc = [net.add_out_buf(f"out_acc_out_{p}_{i}",
                                  (pref + r[0], r[1]))
                  for i, r in enumerate(smeta["outputs"]["acc_out"])]
        vr = smeta["outputs"]["valid_out"]
        pe_v = net.add_out_buf(f"out_valid_{p}", (pref + vr[0], vr[1]))
        acc_out.append(pe_acc)
        valid_out.append(pe_v)
        pe_valid_internal.append((pref + vr[0], vr[1]))

    done_ref = net.add_and_tree("done_and", pe_valid_internal)
    done_out = net.add_out_buf("out_done", done_ref)

    rsub, rmeta = emit_router(spec, name="router")
    net.merge(rsub, "router_")
    net.wire(rst_n, ("router_" + rmeta["inputs"]["rst_n"][0][0], 0))
    net.wire(router_send, ("router_" + rmeta["inputs"]["send_en"][0][0], 0))
    for i, r in enumerate(rmeta["inputs"]["src"]):
        net.wire(router_src[i], ("router_" + r[0], r[1]))
    for i, r in enumerate(rmeta["inputs"]["dst"]):
        net.wire(router_dst[i], ("router_" + r[0], r[1]))
    rb = rmeta["outputs"]["busy"]
    ra = rmeta["outputs"]["arrived"]
    router_busy = net.add_out_buf("out_router_busy", ("router_" + rb[0], rb[1]))
    router_arrived = net.add_out_buf("out_router_arrived",
                                     ("router_" + ra[0], ra[1]))

    sram_dout = []
    for b in range(spec.sram_banks):
        ssub, smeta = emit_sram_bank(spec, name=f"sram_{b}")
        pref = f"sram{b}_"
        net.merge(ssub, pref)
        net.wire(sram_ce[b], (pref + smeta["inputs"]["ce"][0][0], 0))
        net.wire(sram_we[b], (pref + smeta["inputs"]["we"][0][0], 0))
        for i, r in enumerate(smeta["inputs"]["addr"]):
            net.wire(sram_addr[b][i], (pref + r[0], r[1]))
        for i, r in enumerate(smeta["inputs"]["din"]):
            net.wire(sram_din[b][i], (pref + r[0], r[1]))
        douts = [net.add_out_buf(f"out_sram_dout_{b}_{i}", (pref + r[0], r[1]))
                 for i, r in enumerate(smeta["outputs"]["dout"])]
        sram_dout.append(douts)

    meta = {
        "module": name, "netlist": f"{name}.net",
        "inputs": {
            "rst_n": [rst_n], "run": [run],
            "act_in": act_in, "wt_in": wt_in,
            "sram": [{"ce": [sram_ce[b]], "we": [sram_we[b]],
                      "addr": sram_addr[b], "din": sram_din[b]}
                     for b in range(spec.sram_banks)],
            "router_send_en": [router_send],
            "router_src": router_src, "router_dst": router_dst,
        },
        "outputs": {
            "acc_out": acc_out, "valid_out": valid_out, "done": done_out,
            "router_busy": router_busy, "router_arrived": router_arrived,
            "sram_dout": sram_dout,
        },
        "params": {"num_pes": spec.num_pes, "activation_bits": aw,
                   "weight_bits": dw, "accumulator_bits": accw,
                   "pipeline_depth": spec.pipeline_depth,
                   "sram_banks": spec.sram_banks, "addr_bits": addr_bits,
                   "sram_word_bits": width, "noc_nodes": spec.noc_nodes,
                   "node_bits": node_bits,
                   "hop_cycles": spec.noc_per_hop_cycles},
    }
    return net, meta


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(ROOT / "build" / "netlist"))
    args = ap.parse_args()
    spec = FPGASpec()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    metas = {}
    for fn in (emit_sram_bank, emit_router, emit_pe, emit_soc_top):
        net, meta = fn(spec)
        net.write(out / meta["netlist"])
        metas[meta["module"]] = meta
        print(f"wrote {out / meta['netlist']} ({len(net._comps)} components, "
              f"{len(net._wires)} wires)")
    (out / "manifest.json").write_text(json.dumps(metas, indent=2) + "\n",
                                       encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
