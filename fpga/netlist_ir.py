"""Small OHL netlist IR used by the FPGASpec -> OHL emitter.

Text format (line-oriented, no external parser needed):
  NETLIST 1
  MODULE <name>
  COMPONENT <name> <kind> [args...]
  CONST <name> <0|1>
  WIRE <src> <src_port> <dst> <dst_port>

Kinds supported by experiments/fpga_netlist_sim.c:
  BUF, NOT, AND, OR, XOR, NAND, NOR, LUT4 <table>, FDCE,
  BRAM <addr_bits> <width>, FULL_ADDER
"""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Iterable, List, Sequence, Tuple

Ref = Tuple[str, int]


class Netlist:
    def __init__(self, module: str):
        self.module = module
        self._comps: list[tuple[str, str, tuple]] = []
        self._wires: list[tuple[str, int, str, int]] = []
        self._consts: list[tuple[str, int]] = []
        self._names: set[str] = set()
        self._seq = 0

    def _add(self, name: str, kind: str, *args) -> str:
        if name in self._names:
            raise ValueError(f"duplicate netlist component {name}")
        self._names.add(name)
        self._comps.append((name, kind, tuple(args)))
        return name

    def _uniq(self, prefix: str) -> str:
        self._seq += 1
        return f"{prefix}_{self._seq}"

    def comp(self, name: str, kind: str, *args) -> str:
        return self._add(name, kind, *args)

    def wire(self, src: Ref, dst: Ref) -> None:
        self._wires.append((src[0], src[1], dst[0], dst[1]))

    def const_buf(self, name: str, bit: int) -> Ref:
        self._add(name, "BUF")
        self._consts.append((name, 1 if bit else 0))
        return (name, 0)

    def const(self, bit: int) -> Ref:
        name = "__const1" if bit else "__const0"
        if name not in self._names:
            self.const_buf(name, bit)
        return (name, 0)

    def add_lut4(self, name: str, inputs: Sequence[Ref], table: int) -> Ref:
        if len(inputs) > 4:
            raise ValueError("LUT4 has at most 4 inputs")
        padded = list(inputs) + [self.const(0)] * (4 - len(inputs))
        self._add(name, "LUT4", table & 0xFFFF)
        for i, ref in enumerate(padded):
            self.wire(ref, (name, i))
        return (name, 0)

    def add_lut_fn(self, name: str, inputs: Sequence[Ref],
                   table_bits: Sequence[int]) -> Ref:
        """Emit an arbitrary-k-input boolean function as a LUT4 tree.

        `table_bits` has 2**k entries; input 0 is the LSB of the index.
        """
        k = len(inputs)
        if len(table_bits) != (1 << k):
            raise ValueError("truth table size does not match inputs")
        if k > 4:
            split = 1 << (k - 1)
            f0 = self.add_lut_fn(name + "_lo", inputs[:-1], table_bits[:split])
            f1 = self.add_lut_fn(name + "_hi", inputs[:-1], table_bits[split:])
            # mux f0/f1 on inputs[-1]: index = a + 2*b + 4*s -> table 0xCA
            return self.add_lut4(name, [f0, f1, inputs[-1]], 0xCA)
        # all-0 / all-1 shortcut
        if all(b == table_bits[0] for b in table_bits):
            return self.const(1 if table_bits[0] else 0)
        table = 0
        for idx, bit in enumerate(table_bits):
            if bit:
                table |= (1 << idx)
        return self.add_lut4(name, inputs, table)

    def add_lut(self, name: str, inputs: Sequence[Ref],
                fn: Callable[..., int]) -> Ref:
        k = len(inputs)
        bits = []
        for idx in range(1 << k):
            args = [(idx >> i) & 1 for i in range(k)]
            bits.append(1 if fn(*args) else 0)
        return self.add_lut_fn(name, inputs, bits)

    def add_mux(self, name: str, a: Ref, b: Ref, sel: Ref) -> Ref:
        return self.add_lut4(name, [a, b, sel], 0xCA)  # sel ? b : a

    def add_not(self, name: str, a: Ref) -> Ref:
        return self.add_lut(name, [a], lambda x: 1 - x)

    def add_and(self, name: str, a: Ref, b: Ref) -> Ref:
        return self.add_lut(name, [a, b], lambda x, y: x & y)

    def add_or(self, name: str, a: Ref, b: Ref) -> Ref:
        return self.add_lut(name, [a, b], lambda x, y: x | y)

    def add_full_adder(self, name: str, a: Ref, b: Ref, cin: Ref) -> tuple[Ref, Ref]:
        self._add(name, "FULL_ADDER")
        self.wire(a, (name, 0))
        self.wire(b, (name, 1))
        self.wire(cin, (name, 2))
        return (name, 0), (name, 1)

    def add_ripple_add(self, prefix: str, a_bits: Sequence[Ref],
                       b_bits: Sequence[Ref], cin: Ref,
                       width: int) -> tuple[list[Ref], Ref]:
        sums: list[Ref] = []
        carry = cin
        for i in range(width):
            a = a_bits[i] if i < len(a_bits) else self.const(0)
            b = b_bits[i] if i < len(b_bits) else self.const(0)
            s, carry = self.add_full_adder(f"{prefix}_fa{i}", a, b, carry)
            sums.append(s)
        return sums, carry

    def add_and_tree(self, prefix: str, refs: Sequence[Ref]) -> Ref:
        if not refs:
            return self.const(1)
        cur = list(refs)
        level = 0
        while len(cur) > 1:
            nxt: list[Ref] = []
            for i in range(0, len(cur), 2):
                if i + 1 == len(cur):
                    nxt.append(cur[i])
                else:
                    nxt.append(self.add_and(f"{prefix}_l{level}_{i}", cur[i], cur[i + 1]))
            cur = nxt
            level += 1
        return cur[0]

    def add_bus_input(self, net_name: str, width: int = 1) -> list[Ref]:
        if width == 1:
            name = f"in_{net_name}"
            self._add(name, "BUF")
            return [(name, 0)]
        refs = []
        for i in range(width):
            name = f"in_{net_name}_{i}"
            self._add(name, "BUF")
            refs.append((name, 0))
        return refs

    def add_out_buf(self, name: str, ref: Ref) -> Ref:
        self._add(name, "BUF")
        self.wire(ref, (name, 0))
        return (name, 0)

    def merge(self, other: "Netlist", prefix: str) -> dict[str, str]:
        """Flatten another Netlist into this one with a component name prefix."""
        mapping = {name: prefix + name for name in other._names}
        for name, kind, args in other._comps:
            self._add(mapping[name], kind, *args)
        for name, bit in other._consts:
            self._consts.append((mapping[name], bit))
        for s, sp, d, dp in other._wires:
            self._wires.append((mapping[s], sp, mapping[d], dp))
        return mapping

    def add_bus_output(self, port_name: str, width: int, refs: Sequence[Ref]) -> list[Ref]:
        if width == 1:
            name = f"out_{port_name}"
            self._add(name, "BUF")
            self.wire(refs[0], (name, 0))
            return [(name, 0)]
        outs = []
        for i in range(width):
            name = f"out_{port_name}_{i}"
            self._add(name, "BUF")
            self.wire(refs[i], (name, 0))
            outs.append((name, 0))
        return outs

    def to_text(self) -> str:
        lines = ["NETLIST 1", f"MODULE {self.module}"]
        for name, kind, args in self._comps:
            if args:
                lines.append("COMPONENT " + " ".join([name, kind] + [str(a) for a in args]))
            else:
                lines.append(f"COMPONENT {name} {kind}")
        for name, bit in self._consts:
            lines.append(f"CONST {name} {bit}")
        for s, sp, d, dp in self._wires:
            lines.append(f"WIRE {s} {sp} {d} {dp}")
        return "\n".join(lines) + "\n"

    def write(self, path: str | Path) -> None:
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        Path(path).write_text(self.to_text(), encoding="utf-8")
