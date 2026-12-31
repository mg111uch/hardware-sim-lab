/* Circuit layout, auto-placement, and JSON save/load (JS owns x/y coordinates;
 * C owns topology via wasm/ohl_api.c). */
(function (global) {
  'use strict';
  const { KIND, SIG } = global.Ohl;

  const PARTS = {};
  PARTS[KIND.NAND] = { label: 'NAND', symbol: 'NAND', color: '#58a6ff' };
  PARTS[KIND.NOT]  = { label: 'NOT',  symbol: 'NOT',  color: '#58a6ff' };
  PARTS[KIND.AND]  = { label: 'AND',  symbol: 'AND',  color: '#58a6ff' };
  PARTS[KIND.OR]   = { label: 'OR',   symbol: 'OR',   color: '#58a6ff' };
  PARTS[KIND.XOR]  = { label: 'XOR',  symbol: 'XOR',  color: '#58a6ff' };
  PARTS[KIND.NOR]  = { label: 'NOR',  symbol: 'NOR',  color: '#58a6ff' };
  PARTS[KIND.BUF]  = { label: 'BUF / Input', symbol: 'IN', color: '#d2a8ff' };
  PARTS[KIND.DFF]  = { label: 'DFF',  symbol: 'DFF',  color: '#3fb950' };
  PARTS[KIND.REG8]  = { label: 'REG8', symbol: 'REG8', color: '#3fb950' };
  PARTS[KIND.RAM16] = { label: 'RAM 256x16', symbol: 'RAM16', color: '#d2a8ff' };
  PARTS[KIND.DISK16] = { label: 'Disk ctrl', symbol: 'DISK',  color: '#f0883e' };
  PARTS[KIND.BUS16] = { label: 'Bus 16-bit', symbol: 'BUS16', color: '#79c0ff' };
  PARTS[KIND.DEC16] = { label: 'Addr decoder', symbol: 'DEC16', color: '#79c0ff' };
  PARTS[KIND.SCREEN] = { label: 'Screen / terminal', symbol: 'SCREEN', color: '#3fb950' };
  PARTS[KIND.NPU] = { label: 'INT4 NPU 2x2', symbol: 'NPU4', color: '#f0883e' };
  PARTS[KIND.GPU] = { label: 'INT4 GPU 4-lane', symbol: 'GPU4', color: '#a371f7' };
  PARTS[KIND.LUT4] = { label: 'FPGA LUT4', symbol: 'LUT4', color: '#d2a8ff' };
  PARTS[KIND.FDCE] = { label: 'FPGA FDCE', symbol: 'FDCE', color: '#3fb950' };
  PARTS[KIND.BRAM] = { label: 'FPGA BRAM 256x16', symbol: 'BRAM', color: '#d2a8ff' };
  PARTS[KIND.FPGA] = { label: 'FPGA compound block', symbol: 'FPGA', color: '#ffa657' };
  PARTS[KIND.TSU] = { label: 'p-bit TSU 8-spin Ising', symbol: 'TSU', color: '#f778ba' };
  PARTS[KIND.FABRIC] = { label: 'Programmable FPGA fabric (8 LUT4 + 8 FDCE)', symbol: 'FABRIC', color: '#79c0ff' };
  PARTS[KIND.QPU] = { label: '2-qubit quantum processor (QPU)', symbol: 'QPU', color: '#bc8cff' };
  PARTS[KIND.HALF_ADDER]  = { label: 'Half adder', symbol: 'HA', color: '#3fb950' };
  PARTS[KIND.FULL_ADDER]  = { label: 'Full adder', symbol: 'FA', color: '#3fb950' };
  PARTS[KIND.ADDER8_C]   = { label: 'Adder 8-bit', symbol: 'ADD8', color: '#3fb950' };
  PARTS[KIND.ADDER16]    = { label: 'Adder 16-bit', symbol: 'ADD16', color: '#3fb950' };
  PARTS[KIND.ALU16]      = { label: 'ALU 16-bit', symbol: 'ALU16', color: '#3fb950' };
  PARTS[KIND.REG16]      = { label: 'Register 16-bit', symbol: 'REG16', color: '#d2a8ff' };
  PARTS[KIND.PC16]       = { label: 'Program counter', symbol: 'PC16', color: '#d2a8ff' };
  PARTS[KIND.IR16]       = { label: 'Instruction reg', symbol: 'IR16', color: '#d2a8ff' };
  PARTS[KIND.REGFILE4X16]= { label: 'Reg file 4x16', symbol: 'RF4x16', color: '#d2a8ff' };
  PARTS[KIND.CPU16]      = { label: 'CPU 16-bit', symbol: 'CPU16', color: '#58a6ff' };

  function partInfo(kind) { return PARTS[kind] || { label: '?' + kind, symbol: '?', color: '#888' }; }
  function sigClass(s) { return 'sig-' + (s === SIG['1'] ? '1' : s === SIG['0'] ? '0' : s === SIG.X ? 'X' : 'Z'); }
  function sigChar(s) { return s === SIG['1'] ? '1' : s === SIG['0'] ? '0' : s === SIG.X ? 'X' : 'Z'; }

  const LC_KEY = 'ohl.circuit.json';

  class Model {
    constructor(api, cid, name = 'untitled') {
      this.api = api;
      this.cid = cid;
      this.name = name;
      this.layout = new Map(); // id -> {x, y}
    }

    components() {
      const out = [];
      for (let i = 0; i < this.api.count(this.cid); i++) {
        const id = this.api.componentId(this.cid, i);
        const kind = this.api.kind(id);
        out.push({
          id, kind, name: this.api.name(id),
          nIn: this.api.nIn(id), nOut: this.api.nOut(id),
          pos: this.layout.get(id) || { x: 60, y: 60 + i * 60 }
        });
      }
      return out;
    }

    wires() {
      const out = [];
      for (let i = 0; i < this.api.wireCount(this.cid); i++)
        out.push({ index: i, ...this.api.wire(this.cid, i) });
      return out;
    }

    setPos(id, x, y) {
      const GRID = global.Editor ? global.Editor.GRID : 20;
      const sx = Math.round(x / GRID) * GRID, sy = Math.round(y / GRID) * GRID;
      const old = this.layout.get(id) || { x: sx, y: sy };
      this.layout.set(id, { x: sx, y: sy });
      return old;
    }

    /* Longest-path column layout: primary inputs on the left, outputs on right. */
    autoLayout() {
      const comps = this.components();
      const wires = this.wires();
      const depth = new Map(comps.map(c => [c.id, 0]));
      const MAX_DEPTH = 16; /* cap feedback/cyclic wire layout growth */
      for (let iter = 0; iter < Math.min(40, comps.length + 1); iter++) {
        let changed = false;
        for (const w of wires) {
          const d = Math.min(depth.get(w.src) + 1, MAX_DEPTH);
          if (d > depth.get(w.dst)) { depth.set(w.dst, d); changed = true; }
        }
        if (!changed) break;
      }
      const cols = new Map();
      for (const c of comps) {
        const d = depth.get(c.id);
        if (!cols.has(d)) cols.set(d, []);
        cols.get(d).push(c.id);
      }
      this.layout.clear();
      const GRID = global.Editor ? global.Editor.GRID : 10;
      const sizeOf = global.Editor ? global.Editor.sizeOf : () => ({ w: 40, h: 20 });
      const byId = new Map(this.components().map(c => [c.id, c]));
      const dims = id => sizeOf(byId.get(id) || { kind: 0, nIn: 2, nOut: 1 });

      /* Small gate-level circuits: compact topological columns so individual
       * gates and wires stay large and readable (e.g. the 5-NAND half adder). */
      const maxDepth = Math.max(0, ...cols.keys());
      if (comps.length <= 20 && (cols.get(0) || []).length <= 8) {
        let x = GRID;
        for (let d = 0; d <= maxDepth; d++) {
          const ids = (cols.get(d) || []).sort((a, b) => a - b);
          if (!ids.length) continue;
          const colW = Math.max(6 * GRID, ...ids.map(id => dims(id).w + GRID));
          let y = GRID;
          for (const id of ids) {
            this.layout.set(id, { x, y });
            y += dims(id).h + GRID;
          }
          x += colW + 2 * GRID;
        }
        return;
      }

      /* Depth-0 blocks (primary inputs and unwired L2 blocks): shelf packing */
      const roots = (cols.get(0) || []).sort((a, b) => a - b);
      const shelfW = 60 * GRID;
      let rx = GRID, ry = GRID, rowH = 0;
      for (const id of roots) {
        const s = dims(id);
        if (rx > GRID && rx + s.w + GRID > GRID + shelfW) {
          rx = GRID; ry += rowH + GRID; rowH = 0;
        }
        this.layout.set(id, { x: rx, y: ry });
        rx += s.w + GRID;
        rowH = Math.max(rowH, s.h);
      }

      /* Later depth levels in topological columns after the root area */
      let x = GRID + shelfW + GRID;
      for (let d = 1; d <= maxDepth; d++) {
        const ids = (cols.get(d) || []).sort((a, b) => a - b);
        const colW = Math.max(6 * GRID, ...ids.map(id => dims(id).w + GRID));
        let y = GRID;
        for (const id of ids) {
          this.layout.set(id, { x, y });
          y += dims(id).h + GRID;
        }
        x += colW;
      }
    }

    toJSON(snapshot, routes) {
      const comps = this.components().map(c => {
        const obj = { id: c.id, kind: c.kind, name: c.name, x: c.pos.x, y: c.pos.y };
        if (c.kind === KIND.BUF && snapshot) obj.input = snapshot.states.get(c.id).in[0];
        return obj;
      });
      const key = w => `${w.src}:${w.sp}->${w.dst}:${w.dp}`;
      return JSON.stringify({
        version: 1, name: this.name, cycles: this.api.cycles(this.cid),
        components: comps,
        wires: this.wires().map(w => {
          const obj = { src: w.src, sp: w.sp, dst: w.dst, dp: w.dp };
          if (routes && routes.has(key(w)))
            obj.route = routes.get(key(w)).map(p => [p.x, p.y]);
          return obj;
        })
      }, null, 2);
    }

    static fromJSON(api, data) {
      const obj = typeof data === 'string' ? JSON.parse(data) : data;
      if (!obj || obj.version !== 1 || !Array.isArray(obj.components) || !Array.isArray(obj.wires))
        throw new Error('invalid OHL circuit JSON');

      const cid = api.createCircuit();
      const model = new Model(api, cid, obj.name || 'imported');
      const idMap = new Map();
      for (const c of obj.components) {
        const id = api.add(cid, c.kind, c.name || '');
        idMap.set(c.id, id);
        model.setPos(id, Number.isFinite(c.x) ? c.x : 60, Number.isFinite(c.y) ? c.y : 60);
        if (c.kind === KIND.BUF && Number.isFinite(c.input))
          api.setInput(id, c.input);
      }
      model.routes = new Map();
      for (const w of obj.wires) {
        const src = idMap.get(w.src), dst = idMap.get(w.dst);
        if (src === undefined || dst === undefined) continue;
        try {
          api.connect(cid, src, w.sp, dst, w.dp);
          if (Array.isArray(w.route) && w.route.length >= 2)
            model.routes.set(`${src}:${w.sp}->${dst}:${w.dp}`,
                             w.route.map(([x, y]) => ({ x, y })));
        } catch (_) { /* skip invalid wire */ }
      }
      api.settle(cid);
      return model;
    }

    /* Apply saved backend positions keyed by component name */
    applyLayout(positions) {
      if (!positions || typeof positions !== 'object') return 0;
      const byName = new Map(this.components().map(c => [c.name, c]));
      let applied = 0;
      for (const [name, p] of Object.entries(positions)) {
        const c = byName.get(name);
        if (c && p && Number.isFinite(p.x) && Number.isFinite(p.y)) {
          this.setPos(c.id, p.x, p.y);
          applied++;
        }
      }
      return applied;
    }
  }

  global.Model = { Model, PARTS, partInfo, sigClass, sigChar };
})(window);
