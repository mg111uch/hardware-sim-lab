/* Logisim-style circuit editor: grid-snapped components, ports on grid lines,
 * user-clicked multi-node orthogonal (H/V only) wires, live signal colors. */
(function (global) {
  'use strict';
  const { KIND, SIG } = global.Ohl;
  const { partInfo, sigClass } = global.Model;

  const GRID = 10;      // world-unit grid spacing
  const R = 5;          // port radius (world units)
  const PORT_STUB = GRID; /* perpendicular lead length leaving/entering a port */

  function snap(v) { return Math.round(v / GRID) * GRID; }
  function snapPt(p) { return { x: snap(p.x), y: snap(p.y) }; }
  /* Up to 8 ports per side sit on vertical edges; extras wrap onto top/bottom
   * edges so wide blocks (ALU16, RAM16, REGFILE) stay compact and grid-aligned. */
  function portSplit(n) { return { edge: Math.min(n, 8), extra: Math.max(0, n - 8) }; }
  function sizeOf(comp) {
    if (comp.kind === KIND.SCREEN) return { w: 320, h: 200 }; // character display
    if (comp.kind === KIND.CPU16) return { w: 240, h: 180 }; // same 4:3 ratio as XPUs
    if (comp.kind === KIND.NPU) return { w: 240, h: 180 }; // 2x2 INT4 systolic array
    if (comp.kind === KIND.GPU) return { w: 240, h: 180 }; // 4-lane INT4 SIMT GPU
    if (comp.kind === KIND.FPGA) return { w: 240, h: 180 }; // compound FPGA fabric block
    if (comp.kind === KIND.TSU) return { w: 240, h: 160 }; // 8-p-bit Ising TSU
    if (comp.kind === KIND.FABRIC) return { w: 260, h: 180 }; // 8 LUT4+FDCE fabric
    if (comp.kind === KIND.QPU) return { w: 240, h: 160 }; // 2-qubit quantum processor
    if (comp.kind === KIND.REG8) return { w: 200, h: 180 }; // 8 grid-aligned ports per side
    if (comp.kind === KIND.DFF)  return { w: 100, h: 40 };
    const ins = portSplit(comp.nIn), outs = portSplit(comp.nOut);
    return {
      w: GRID * (Math.max(ins.extra, outs.extra, 3) + 1),
      h: GRID * (Math.max(ins.edge, outs.edge, 1) + 1)
    };
  }
  function hasBubble(kind) {
    return kind === KIND.NAND || kind === KIND.NOR || kind === KIND.NOT;
  }

  /* Project "to" onto an H/V line through "from" so every segment is right-angled. */
  function orthoProject(from, to) {
    const dx = to.x - from.x, dy = to.y - from.y;
    if (dx === 0 || dy === 0) return { x: to.x, y: to.y };
    return Math.abs(dx) >= Math.abs(dy) ? { x: to.x, y: from.y } : { x: from.x, y: to.y };
  }
  function simplify(points) {
    const uniq = points.filter((p, i) =>
      i === 0 || p.x !== points[i - 1].x || p.y !== points[i - 1].y);
    const out = [];
    for (let i = 0; i < uniq.length; i++) {
      if (i > 0 && i < uniq.length - 1) {
        const a = uniq[i - 1], b = uniq[i], c = uniq[i + 1];
        if ((a.x === b.x && b.x === c.x) || (a.y === b.y && b.y === c.y)) continue;
      }
      out.push(uniq[i]);
    }
    return out;
  }
  function orthoPath(points) {
    const out = [points[0]];
    for (let i = 1; i < points.length; i++) {
      const a = out[out.length - 1], b = points[i];
      if (a.x !== b.x && a.y !== b.y) out.push({ x: b.x, y: a.y });
      out.push({ x: b.x, y: b.y });
    }
    return simplify(out);
  }
  /* CPU16 has hundreds of bus ports: distribute inputs uniformly on left+top
   * and outputs uniformly on right+bottom, proportional to edge lengths, so
   * every edge carries evenly spaced ports (normal returned matching edge). */
  function cpuPortGeometry(comp, dir, port) {
    const s = sizeOf(comp);
    const n = dir === 'in' ? comp.nIn : comp.nOut;
    const vertical = Math.round(n * s.h / (s.w + s.h));
    if (dir === 'in') {
      if (port < vertical)
        return { x: 0, y: s.h * (port + 1) / (vertical + 1), nx: -1, ny: 0 };
      const k = port - vertical, topN = n - vertical;
      return { x: s.w * (k + 1) / (topN + 1), y: 0, nx: 0, ny: -1 };
    }
    if (port < vertical)
      return { x: s.w, y: s.h * (port + 1) / (vertical + 1), nx: 1, ny: 0 };
    const k = port - vertical, bottomN = n - vertical;
    return { x: s.w * (k + 1) / (bottomN + 1), y: s.h, nx: 0, ny: 1 };
  }

  /* Outward unit normal of a port edge: left/right for side ports, top/bottom
   * for wrapped extra ports. Wires must leave an output and enter an input
   * along this normal so the first/last segment is perpendicular to the edge. */
  function portNormal(comp, dir, port) {
    if (comp.kind === KIND.CPU16) {
      const g = cpuPortGeometry(comp, dir, port);
      return { x: g.nx, y: g.ny };
    }
    const edge = Math.min(dir === 'in' ? comp.nIn : comp.nOut, 8);
    if (port < edge) return dir === 'in' ? { x: -1, y: 0 } : { x: 1, y: 0 };
    return dir === 'in' ? { x: 0, y: -1 } : { x: 0, y: 1 };
  }
  function dedupePoints(points) {
    return points.filter((p, i) => i === 0 ||
      p.x !== points[i - 1].x || p.y !== points[i - 1].y);
  }
  /* Make every segment H/V by inserting one corner between diagonal pairs;
   * never drops explicit points (port + stub remain at both ends). */
  function orthogonalPath(points) {
    const out = [points[0]];
    for (let i = 1; i < points.length; i++) {
      const a = out[out.length - 1], b = points[i];
      if (a.x !== b.x && a.y !== b.y) out.push({ x: b.x, y: a.y });
      out.push({ x: b.x, y: b.y });
    }
    return dedupePoints(out);
  }
  /* Collapse duplicate points and collinear segments (including reversals);
   * a closed spur a->b->a cancels completely instead of retracing itself. */
  function simplifyOrtho(points) {
    const out = [];
    for (const src of points) {
      let p = { x: src.x, y: src.y };
      if (out.length &&
          out[out.length - 1].x === p.x && out[out.length - 1].y === p.y) continue;
      while (out.length >= 2) {
        const a = out[out.length - 2], b = out[out.length - 1];
        const colX = a.x === b.x && b.x === p.x;
        const colY = a.y === b.y && b.y === p.y;
        if (!colX && !colY) break;
        out.pop();
        if (out.length &&
            out[out.length - 1].x === p.x && out[out.length - 1].y === p.y) {
          p = null;
          break;
        }
      }
      if (p) out.push(p);
    }
    return out;
  }
  function intervalsOverlap(a0, a1, b0, b1) {
    const lo = Math.max(Math.min(a0, a1), Math.min(b0, b1));
    const hi = Math.min(Math.max(a0, a1), Math.max(b0, b1));
    return lo <= hi;
  }
  function heapPush(h, it) {
    h.push(it);
    let i = h.length - 1;
    while (i > 0) {
      const p = (i - 1) >> 1;
      if (h[p].f <= h[i].f) break;
      [h[p], h[i]] = [h[i], h[p]];
      i = p;
    }
  }
  const GK_OFF = 4096, GK_W = 8192;
  function gvKey(x, y) { return (x + GK_OFF) * GK_W + (y + GK_OFF); }
  function geKey(x1, y1, x2, y2) {
    if (y1 === y2) return gvKey(Math.min(x1, x2), y1) * 2;
    return gvKey(x1, Math.min(y1, y2)) * 2 + 1;
  }
  function heapPop(h) {
    const top = h[0], last = h.pop();
    if (h.length) {
      h[0] = last;
      let i = 0;
      for (;;) {
        const l = i * 2 + 1, r = l + 1;
        let n = i;
        if (l < h.length && h[l].f < h[n].f) n = l;
        if (r < h.length && h[r].f < h[n].f) n = r;
        if (n === i) break;
        [h[n], h[i]] = [h[i], h[n]];
        i = n;
      }
    }
    return top;
  }
  /* Return the overlapping interval of two collinear orthogonal segments. */
  function collinearOverlapInfo(a, b, c, d) {
    const pVert = a.x === b.x, qVert = c.x === d.x;
    if (pVert !== qVert) return null;
    if (pVert) {
      if (a.x !== c.x) return null;
      const lo = Math.max(Math.min(a.y, b.y), Math.min(c.y, d.y));
      const hi = Math.min(Math.max(a.y, b.y), Math.max(c.y, d.y));
      return lo <= hi ? { axis: 'y', fixed: a.x, lo, hi } : null;
    }
    if (a.y !== c.y) return null;
    const lo = Math.max(Math.min(a.x, b.x), Math.min(c.x, d.x));
    const hi = Math.min(Math.max(a.x, b.x), Math.max(c.x, d.x));
    return lo <= hi ? { axis: 'x', fixed: a.y, lo, hi } : null;
  }
  function overlapWithinStub(info, p, s) {
    if (p.x === s.x) {
      return info.axis === 'y' && info.fixed === p.x &&
             info.lo >= Math.min(p.y, s.y) && info.hi <= Math.max(p.y, s.y);
    }
    return info.axis === 'x' && info.fixed === p.y &&
           info.lo >= Math.min(p.x, s.x) && info.hi <= Math.max(p.x, s.x);
  }
  function pathConflictsWith(path, occupied, rejectCrossings, ctx = null) {
    for (let i = 0; i + 1 < path.length; i++) {
      for (const seg of occupied) {
        const info = collinearOverlapInfo(path[i], path[i + 1], seg.a, seg.b);
        if (info) {
          let allowed = false;
          if (ctx) {
            if (i === 0 && seg.src === ctx.srcId && seg.sp === ctx.sp &&
                overlapWithinStub(info, ctx.start, ctx.startStub)) allowed = true;
            if (i === path.length - 2 && seg.dst === ctx.dstId &&
                seg.dp === ctx.dp &&
                overlapWithinStub(info, ctx.endStub, ctx.end)) allowed = true;
          }
          if (!allowed) return true;
          continue;
        }
        if (rejectCrossings && segmentsMeet(path[i], path[i + 1], seg.a, seg.b))
          return true;
      }
    }
    return false;
  }
  function segmentsMeet(p1, p2, q1, q2) {
    const pVert = p1.x === p2.x, qVert = q1.x === q2.x;
    if (pVert === qVert) {
      if (pVert) return p1.x === q1.x && intervalsOverlap(p1.y, p2.y, q1.y, q2.y);
      return p1.y === q1.y && intervalsOverlap(p1.x, p2.x, q1.x, q2.x);
    }
    const v1 = pVert ? p1 : q1, v2 = pVert ? p2 : q2;
    const h1 = pVert ? q1 : p1, h2 = pVert ? q2 : p2;
    return v1.x >= Math.min(h1.x, h2.x) && v1.x <= Math.max(h1.x, h2.x) &&
           h1.y >= Math.min(v1.y, v2.y) && h1.y <= Math.max(v1.y, v2.y);
  }
  function isSimpleOrtho(points) {
    if (points.length < 2) return false;
    for (let i = 0; i + 1 < points.length; i++) {
      const a = points[i], b = points[i + 1];
      if (a.x !== b.x && a.y !== b.y) return false;
      if (a.x === b.x && a.y === b.y) return false;
      if (i + 2 < points.length) {
        const c = points[i + 2];
        if ((a.x === b.x && b.x === c.x) || (a.y === b.y && b.y === c.y))
          return false; // collinear turns should already be collapsed
      }
    }
    for (let i = 0; i + 1 < points.length; i++)
      for (let j = i + 2; j + 1 < points.length; j++)
        if (segmentsMeet(points[i], points[i + 1], points[j], points[j + 1]))
          return false;
    return true;
  }
  function validWirePath(points, start, end, sn, en) {
    const p = simplifyOrtho(points);
    if (p.length < 2) return null;
    if (p[0].x !== start.x || p[0].y !== start.y ||
        p[p.length - 1].x !== end.x || p[p.length - 1].y !== end.y) return null;
    if (!isSimpleOrtho(p)) return null;
    const first = p[1], lastPrev = p[p.length - 2], last = p[p.length - 1];
    const d1x = Math.sign(first.x - start.x), d1y = Math.sign(first.y - start.y);
    if (d1x !== sn.x || d1y !== sn.y ||
        Math.abs(first.x - start.x) + Math.abs(first.y - start.y) < PORT_STUB)
      return null;
    const d2x = Math.sign(last.x - lastPrev.x), d2y = Math.sign(last.y - lastPrev.y);
    if (d2x !== -en.x || d2y !== -en.y ||
        Math.abs(last.x - lastPrev.x) + Math.abs(last.y - lastPrev.y) < PORT_STUB)
      return null;
    return p;
  }

  /* Strip the old endpoints and their normal stubs from a saved route so
   * component moves regenerate fresh perpendicular leads without drift. */
  function extractBends(route) {
    if (!Array.isArray(route) || route.length < 2) return [];
    const pts = route.slice();
    const first = pts.shift(), last = pts.pop();
    const isStub = (p, q) =>
      (p.x === q.x && Math.abs(p.y - q.y) === PORT_STUB) ||
      (p.y === q.y && Math.abs(p.x - q.x) === PORT_STUB);
    if (pts.length && first && isStub(first, pts[0])) pts.shift();
    if (pts.length && last && isStub(last, pts[pts.length - 1])) pts.pop();
    return pts.filter(p => !(first && p.x === first.x && p.y === first.y) &&
                           !(last && p.x === last.x && p.y === last.y));
  }
  function wireKey(w) { return `${w.src}:${w.sp}->${w.dst}:${w.dp}`; }

  class Editor {
    constructor(canvas, app) {
      this.canvas = canvas;
      this.ctx = canvas.getContext('2d');
      this.app = app;
      this.view = { zoom: 1, panX: 0, panY: 0 };
      this.routes = new Map();  // wireKey -> [world {x,y}, ...] grid points
      this.screenScroll = new Map(); // screen component id -> lines scrolled up from bottom
      this.pending = null;      // {from:{id,dir,port}, nodes:[...], cursor:{x,y}, downX, downY}
      this.drag = null;
      this.wireDrag = null;
      this._routeSig = null;
      this.pan = null;
      this.hoverPort = null;
      this.bind();
      this.resize();
    }

    toScreen(x, y) {
      return { x: x * this.view.zoom + this.view.panX, y: y * this.view.zoom + this.view.panY };
    }
    toWorld(x, y) {
      return { x: (x - this.view.panX) / this.view.zoom, y: (y - this.view.panY) / this.view.zoom };
    }
    /* Power switch on a component's bottom-right bezel (screen coordinates) */
    powerRect(comp) {
      const p = this.toScreen(comp.pos.x, comp.pos.y), s = sizeOf(comp), z = this.view.zoom;
      const w = Math.max(28, 24 * z), h = Math.max(14, 11 * z);
      return { x: p.x + s.w * z - w - 6 * z, y: p.y + s.h * z - h - 2 * z, w, h };
    }
    screenPowerRect(comp) { return this.powerRect(comp); }
    drawPowerSwitch(ctx, c, on) {
      const bp = this.powerRect(c);
      ctx.fillStyle = on ? '#238636' : '#1c2330';
      ctx.strokeStyle = on ? '#3fb950' : '#7d8590';
      ctx.lineWidth = 1.2;
      ctx.beginPath(); ctx.roundRect(bp.x, bp.y, bp.w, bp.h, 3); ctx.fill(); ctx.stroke();
      ctx.fillStyle = on ? '#fff' : '#8b949e';
      ctx.font = `bold ${Math.max(8, 9 * this.view.zoom)}px system-ui, sans-serif`;
      ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
      ctx.fillText('⏻', bp.x + bp.w / 2, bp.y + bp.h / 2 + 0.5);
      ctx.textBaseline = 'alphabetic';
    }
    resize() {
      const dpr = window.devicePixelRatio || 1;
      const rect = this.canvas.getBoundingClientRect();
      this.canvas.width = Math.max(1, Math.round(rect.width * dpr));
      this.canvas.height = Math.max(1, Math.round(rect.height * dpr));
      this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      this.w = rect.width; this.h = rect.height;
      this.redraw();
    }

    portWorldPos(comp, dir, port) {
      const p = comp.pos, s = sizeOf(comp);
      if (comp.kind === KIND.CPU16) {
        const g = cpuPortGeometry(comp, dir, port);
        return { x: p.x + g.x, y: p.y + g.y };
      }
      const count = dir === 'in' ? comp.nIn : comp.nOut;
      const edge = Math.min(count, 8);
      if (port < edge) {
        /* Evenly distribute vertical-edge ports along the full height,
         * snapped to the grid with symmetric top/bottom margins. */
        const step = Math.max(GRID, Math.floor(s.h / (edge + 1) / GRID) * GRID);
        const offset = Math.round((s.h - step * (edge + 1)) / (2 * GRID)) * GRID;
        return {
          x: p.x + (dir === 'in' ? 0 : s.w),
          y: p.y + offset + step * (port + 1)
        };
      }
      const k = port - edge;
      const extra = count - edge;
      let step, offset;
      if ((extra + 1) * GRID <= s.w) {
        step = Math.max(GRID, Math.floor(s.w / (extra + 1) / GRID) * GRID);
        offset = Math.round((s.w - step * (extra + 1)) / (2 * GRID)) * GRID;
      } else {
        /* Dense port banks (CPU16 buses) pack within the block width. */
        step = s.w / (extra + 1);
        offset = 0;
      }
      return {
        x: p.x + offset + step * (k + 1),
        y: p.y + (dir === 'in' ? 0 : s.h)
      };
    }
    portPos(comp, dir, port) {
      const q = this.portWorldPos(comp, dir, port);
      return this.toScreen(q.x, q.y);
    }
    portStubWorld(comp, dir, port) {
      const p = this.portWorldPos(comp, dir, port);
      const n = portNormal(comp, dir, port);
      return { x: p.x + n.x * PORT_STUB, y: p.y + n.y * PORT_STUB };
    }
    buildWirePath(a, sp, b, dp, bends = [], occupied = [], occGrid = null) {
      const start = this.portWorldPos(a, 'out', sp);
      const end = this.portWorldPos(b, 'in', dp);
      const sn = portNormal(a, 'out', sp), en = portNormal(b, 'in', dp);
      const ss = { x: start.x + sn.x * PORT_STUB, y: start.y + sn.y * PORT_STUB };
      const es = { x: end.x + en.x * PORT_STUB, y: end.y + en.y * PORT_STUB };
      const candidates = [];
      const ctx = {
        srcId: a.id, sp, dstId: b.id, dp,
        start, startStub: ss, end, endStub: es
      };
      const add = inner => candidates.push(orthogonalPath(
        [start, ss, ...inner, es, end]));
      if (bends && bends.length) {
        /* User/dragged bends win whenever they stay loop-free and do not
         * overlap another wire (shared-port lead overlap excepted). */
        const bendClean = validWirePath(
          orthogonalPath([start, ss, ...bends, es, end]), start, end, sn, en);
        if (bendClean && !pathConflictsWith(bendClean, occupied, false, ctx))
          return bendClean;
      }
      add([]);
      add([{ x: es.x, y: ss.y }]);
      add([{ x: ss.x, y: es.y }]);
      const midX = snap((ss.x + es.x) / 2), midY = snap((ss.y + es.y) / 2);
      add([{ x: midX, y: ss.y }, { x: midX, y: es.y }]);
      add([{ x: ss.x, y: midY }, { x: es.x, y: midY }]);
      for (const dist of [3, 5, 8, 12, 16, 24]) {
        const upY = snap(Math.min(ss.y, es.y) - dist * PORT_STUB);
        const dnY = snap(Math.max(ss.y, es.y) + dist * PORT_STUB);
        const lfX = snap(Math.min(ss.x, es.x) - dist * PORT_STUB);
        const rtX = snap(Math.max(ss.x, es.x) + dist * PORT_STUB);
        add([{ x: ss.x, y: upY }, { x: es.x, y: upY }]);
        add([{ x: ss.x, y: dnY }, { x: es.x, y: dnY }]);
        add([{ x: lfX, y: ss.y }, { x: lfX, y: es.y }]);
        add([{ x: rtX, y: ss.y }, { x: rtX, y: es.y }]);
      }
      const choose = rejectCrossings => {
        for (const raw of candidates) {
          const clean = validWirePath(raw, start, end, sn, en);
          if (clean && !pathConflictsWith(clean, occupied, rejectCrossings, ctx))
            return clean;
        }
        return null;
      };
      const simple = choose(true) || choose(false);
      if (simple) return simple;
      const detour = this.findDetourPath(start, end, sn, en, ss, es, occupied, occGrid);
      if (detour && !pathConflictsWith(detour, occupied, false, ctx))
        return detour;
      return validWirePath(candidates[0], start, end, sn, en) ||
             simplifyOrtho(candidates[0] || [start, end]);
    }
    findDetourPath(start, end, sn, en, ss, es, occupied, occGrid = null) {
      const g = v => Math.round(v / GRID);
      const sx = g(ss.x), sy = g(ss.y), tx = g(es.x), ty = g(es.y);
      const minX = Math.min(sx, tx), maxX = Math.max(sx, tx);
      const minY = Math.min(sy, ty), maxY = Math.max(sy, ty);
      const edges = occGrid ? occGrid.edges : new Set();
      const verts = occGrid ? occGrid.verts : new Set();
      if (!occGrid) {
        for (const seg of occupied) {
          let x = g(seg.a.x), y = g(seg.a.y);
          const x2 = g(seg.b.x), y2 = g(seg.b.y);
          if (x === x2 && y === y2) continue;
          const dx = Math.sign(x2 - x), dy = Math.sign(y2 - y);
          verts.add(gvKey(x, y));
          while (x !== x2 || y !== y2) {
            const nx = x + dx, ny = y + dy;
            edges.add(geKey(x, y, nx, ny));
            x = nx; y = ny;
            verts.add(gvKey(x, y));
          }
        }
      }
      const dirs = [[1, 0, 0], [-1, 0, 0], [0, 1, 1], [0, -1, 1]];
      const EXPAND_CAP = 6000;
      const search = (avoidVerts, margin) => {
        const x0 = minX - margin, x1 = maxX + margin;
        const y0 = minY - margin, y1 = maxY + margin;
        const open = [], best = new Map(), came = new Map();
        let pops = 0;
        const startKey = gvKey(sx, sy) * 2 + 2;
        best.set(startKey, 0);
        heapPush(open, { f: Math.abs(sx - tx) + Math.abs(sy - ty),
                         g: 0, x: sx, y: sy, axis: 2, key: startKey });
        while (open.length) {
          if (++pops > EXPAND_CAP) return null;
          const cur = heapPop(open);
          if (cur.g !== best.get(cur.key)) continue;
          if (cur.x === tx && cur.y === ty) {
            const pts = [];
            let st = cur;
            while (st) {
              pts.push({ x: st.x * GRID, y: st.y * GRID });
              const prev = came.get(st.key);
              if (!prev) break;
              st = prev;
            }
            pts.reverse();
            return pts;
          }
          for (let d = 0; d < 4; d++) {
            const nx = cur.x + dirs[d][0], ny = cur.y + dirs[d][1];
            if (nx < x0 || nx > x1 || ny < y0 || ny > y1) continue;
            if (edges.has(geKey(cur.x, cur.y, nx, ny))) continue;
            if (avoidVerts && verts.has(gvKey(nx, ny)) && !(nx === tx && ny === ty))
              continue;
            const na = dirs[d][2];
            const ng = cur.g + 1 + (cur.axis !== 2 && cur.axis !== na ? 4 : 0);
            const nk = gvKey(nx, ny) * 2 + na;
            if (best.has(nk) && best.get(nk) <= ng) continue;
            best.set(nk, ng);
            came.set(nk, { x: cur.x, y: cur.y, axis: cur.axis, key: cur.key });
            heapPush(open, { f: ng + Math.abs(nx - tx) + Math.abs(ny - ty),
                             g: ng, x: nx, y: ny, axis: na, key: nk });
          }
        }
        return null;
      };
      const pts = search(true, 8) || search(false, 8) ||
                  search(true, 20) || search(false, 20) || search(false, 48);
      if (!pts) return null;
      return validWirePath(orthogonalPath([start, ...pts, end]),
                           start, end, sn, en);
    }

    hitPort(sx, sy, preferDir = null) {
      const tol = Math.max(4, 9 * this.view.zoom);
      let best = null, bestD = tol;
      for (const c of this.app.model.components()) {
        for (const dir of ['in', 'out']) {
          if (preferDir && dir !== preferDir) continue;
          const count = dir === 'in' ? c.nIn : c.nOut;
          for (let port = 0; port < count; port++) {
            const q = this.portPos(c, dir, port);
            const d = Math.hypot(q.x - sx, q.y - sy);
            if (d < bestD) { bestD = d; best = { id: c.id, dir, port, ...q }; }
          }
        }
      }
      return best;
    }

    hitComp(sx, sy) {
      const comps = this.app.model.components();
      for (let i = comps.length - 1; i >= 0; i--) {
        const c = comps[i], p = this.toScreen(c.pos.x, c.pos.y), s = sizeOf(c);
        const w = s.w * this.view.zoom, h = s.h * this.view.zoom;
        if (sx >= p.x && sx <= p.x + w && sy >= p.y && sy <= p.y + h) return c;
      }
      return null;
    }

    fitView() {
      const comps = this.app.model.components();
      if (!comps.length) { this.view = { zoom: 1, panX: 0, panY: 0 }; this.redraw(); return; }
      let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
      for (const c of comps) {
        const s = sizeOf(c);
        x0 = Math.min(x0, c.pos.x); y0 = Math.min(y0, c.pos.y);
        x1 = Math.max(x1, c.pos.x + s.w + 8); y1 = Math.max(y1, c.pos.y + s.h);
      }
      const pad = 30;
      const z = Math.min((this.w - pad * 2) / Math.max(1, x1 - x0),
                         (this.h - pad * 2) / Math.max(1, y1 - y0), 1.5);
      this.view.zoom = Math.max(0.2, z);
      this.view.panX = pad - x0 * this.view.zoom;
      this.view.panY = pad - y0 * this.view.zoom;
      this.redraw();
    }

    routeSignature() {
      const comps = this.app.model.components();
      const wires = this.app.model.wires();
      let sig = '';
      for (const c of comps)
        sig += `${c.id}:${c.pos.x},${c.pos.y},${c.kind},${c.nIn},${c.nOut};`;
      for (const w of wires)
        sig += `${w.src}:${w.sp}>${w.dst}:${w.dp};`;
      return sig;
    }
    ensureRoutes() {
      const sig = this.routeSignature();
      if (sig !== this._routeSig) this.syncRoutes();
    }
    /* Routes are JS-owned (C stores only src/sp/dst/dp). Keep them consistent
     * with the circuit, update endpoints when components move, and auto-route
     * any wire that has no explicit user path. */
    syncRoutes() {
      const comps = new Map(this.app.model.components().map(c => [c.id, c]));
      const wires = this.app.model.wires();
      const keys = new Set(wires.map(wireKey));
      for (const k of [...this.routes.keys()])
        if (!keys.has(k)) this.routes.delete(k);
      const occupied = []; // segments of wires already placed this pass
      const occGrid = { edges: new Set(), verts: new Set() };
      const addPathToOcc = path => {
        for (let i = 0; i + 1 < path.length; i++) {
          let x = Math.round(path[i].x / GRID), y = Math.round(path[i].y / GRID);
          const x2 = Math.round(path[i + 1].x / GRID);
          const y2 = Math.round(path[i + 1].y / GRID);
          if (x === x2 && y === y2) continue;
          const dx = Math.sign(x2 - x), dy = Math.sign(y2 - y);
          occGrid.verts.add(gvKey(x, y));
          while (x !== x2 || y !== y2) {
            const nx = x + dx, ny = y + dy;
            occGrid.edges.add(geKey(x, y, nx, ny));
            x = nx; y = ny;
            occGrid.verts.add(gvKey(x, y));
          }
        }
      };
      let ordered = wires;
      if (this.wireDrag) {
        const active = wires.find(w => wireKey(w) === this.wireDrag.key);
        if (active)
          ordered = [active, ...wires.filter(w => wireKey(w) !== this.wireDrag.key)];
      }
      for (const w of ordered) {
        const a = comps.get(w.src), b = comps.get(w.dst);
        if (!a || !b) continue;
        const key = wireKey(w);
        const segEntry = (p, q) => ({
          a: p, b: q, src: w.src, sp: w.sp, dst: w.dst, dp: w.dp
        });
        if (this.wireDrag && key === this.wireDrag.key) {
          const held = this.routes.get(key);
          if (held && held.length >= 2) {
            for (let i = 0; i + 1 < held.length; i++)
              occupied.push(segEntry(held[i], held[i + 1]));
            addPathToOcc(held);
            continue;
          }
        }
        const existing = this.routes.get(key);
        const bends = existing ? extractBends(existing) : [];
        const path = this.buildWirePath(a, w.sp, b, w.dp, bends, occupied, occGrid);
        this.routes.set(key, path);
        for (let i = 0; i + 1 < path.length; i++)
          occupied.push(segEntry(path[i], path[i + 1]));
        addPathToOcc(path);
      }
      this._routeSig = this.routeSignature();
    }
    setRoutes(routes) { this.routes = new Map(routes || []); this.syncRoutes(); }

    tryConnect(start, end, route) {
      const src = start.dir === 'out' ? start : end;
      const dst = start.dir === 'in' ? start : end;
      try {
        this.app.api.connect(this.app.model.cid, src.id, src.port, dst.id, dst.port);
        if (route) this.routes.set(wireKey({ src: src.id, sp: src.port, dst: dst.id, dp: dst.port }), route);
        this.app.onChange();
      } catch (err) { this.app.log(err.message, 'err'); }
    }

    bind() {
      const c = this.canvas;
      c.addEventListener('contextmenu', e => {
        e.preventDefault();
        if (this.pending) { this.pending = null; this.hoverPort = null; this.redraw(); }
      });
      c.addEventListener('mousedown', e => {
        const rect = c.getBoundingClientRect();
        const sx = e.clientX - rect.left, sy = e.clientY - rect.top;
        const world = this.toWorld(sx, sy);
        const snapped = snapPt(world);
        const tool = this.app.tool;

        if (e.button === 1) {
          this.pan = { sx, sy, panX: this.view.panX, panY: this.view.panY };
          e.preventDefault(); return;
        }
        if (!this.app.inView()) {
          for (const c of this.app.model.components()) {
            if (c.kind !== KIND.SCREEN && c.kind !== KIND.NPU && c.kind !== KIND.GPU &&
                c.kind !== KIND.FPGA && c.kind !== KIND.TSU &&
                c.kind !== KIND.QPU) continue;
            const b = this.powerRect(c);
            if (sx >= b.x && sx <= b.x + b.w && sy >= b.y && sy <= b.y + b.h) {
              if (c.kind === KIND.SCREEN) this.app.togglePower();
              else this.app.toggleXpuPower(c.kind);
              return;
            }
          }
        }
        if (this.app.inView()) {
          const comp = this.hitComp(sx, sy);
          this.app.onSelect(comp ? comp.id : null);
          if (!comp) this.pan = { sx, sy, panX: this.view.panX, panY: this.view.panY };
          this.redraw();
          return;
        }
        if (tool !== 'select' && tool !== 'delete' && Number.isInteger(tool)) {
          const name = partInfo(tool).label.split(' ')[0].toLowerCase() + '_' +
                       (this.app.api.count(this.app.model.cid) + 1);
          const id = this.app.api.add(this.app.model.cid, tool, name);
          const s = sizeOf({ kind: tool, nIn: this.app.api.nIn(id), nOut: this.app.api.nOut(id) });
          this.app.model.setPos(id, snap(world.x - s.w / 2), snap(world.y - s.h / 2));
          if (!e.shiftKey) this.app.setTool('select');
          this.app.onChange();
          return;
        }
        if (tool === 'delete') {
          const port = this.hitPort(sx, sy);
          if (port) { this.app.api.removeComponent(port.id); this.app.onChange(); return; }
          const comp = this.hitComp(sx, sy);
          if (comp) { this.app.api.removeComponent(comp.id); this.app.onChange(); return; }
          const wi = this.hitWire(sx, sy);
          if (wi >= 0) { this.app.api.removeWire(this.app.model.cid, wi); this.app.onChange(); }
          return;
        }

        /* Multi-click orthogonal wire routing takes priority while pending */
        if (this.pending) {
          const port = this.hitPort(sx, sy);
          if (port && port.dir !== this.pending.from.dir) {
            const comp = this.app.model.components().find(c => c.id === port.id);
            const target = comp ? this.portWorldPos(comp, port.dir, port.port) : snapped;
            const route = orthoPath([...this.pending.nodes, target]);
            this.tryConnect(this.pending.from, port, route);
            this.pending = null; this.hoverPort = null;
            this.redraw(); return;
          }
          if (port) { /* restart from new port of same direction */
            const comp = this.app.model.components().find(c => c.id === port.id);
            const pos = comp ? this.portWorldPos(comp, port.dir, port.port) : snapped;
            const stub = comp ? this.portStubWorld(comp, port.dir, port.port) : pos;
            this.pending = { from: { id: port.id, dir: port.dir, port: port.port },
                             nodes: [pos, stub], cursor: stub, downX: sx, downY: sy };
            this.redraw(); return;
          }
          const last = this.pending.nodes[this.pending.nodes.length - 1];
          const node = orthoProject(last, snapped);
          if (node.x !== last.x || node.y !== last.y) {
            this.pending.nodes.push(node);
            this.pending.nodes = simplifyOrtho(this.pending.nodes);
          }
          this.pending.cursor = snapped;
          this.redraw(); return;
        }

        const port = this.hitPort(sx, sy);
        if (port) {
          const comp = this.app.model.components().find(c => c.id === port.id);
          const pos = comp ? this.portWorldPos(comp, port.dir, port.port) : snapped;
          const stub = comp ? this.portStubWorld(comp, port.dir, port.port) : pos;
          this.pending = { from: { id: port.id, dir: port.dir, port: port.port },
                           nodes: [pos, stub], cursor: stub, downX: sx, downY: sy };
          this.redraw(); return;
        }
        const comp = this.hitComp(sx, sy);
        if (comp) {
          this.app.onSelect(comp.id);
          this.drag = { id: comp.id, dx: world.x - comp.pos.x, dy: world.y - comp.pos.y };
          this.redraw();
          return;
        }
        if (tool === 'select') {
          const wireHit = this.hitWireSegment(sx, sy);
          if (wireHit && this.startWireDrag(wireHit, world)) {
            this.app.onSelect(null);
            this.redraw();
            return;
          }
        }
        this.app.onSelect(null);
        this.pan = { sx, sy, panX: this.view.panX, panY: this.view.panY };
        this.redraw();
      });

      c.addEventListener('mousemove', e => {
        const rect = c.getBoundingClientRect();
        const sx = e.clientX - rect.left, sy = e.clientY - rect.top;
        let overPower = false;
        if (!this.app.inView()) {
          for (const cc of this.app.model.components()) {
            if (cc.kind !== KIND.SCREEN && cc.kind !== KIND.NPU && cc.kind !== KIND.GPU &&
                cc.kind !== KIND.FPGA && cc.kind !== KIND.TSU &&
                cc.kind !== KIND.QPU) continue;
            const b = this.powerRect(cc);
            if (sx >= b.x && sx <= b.x + b.w && sy >= b.y && sy <= b.y + b.h) {
              overPower = true; break;
            }
          }
        }
        c.style.cursor = overPower ? 'pointer' : 'crosshair';
        if (this.pan) {
          this.view.panX = this.pan.panX + sx - this.pan.sx;
          this.view.panY = this.pan.panY + sy - this.pan.sy;
          this.redraw(); return;
        }
        if (this.wireDrag) {
          this.updateWireDrag(this.toWorld(sx, sy));
          c.style.cursor = this.wireDrag.horizontal ? 'ns-resize' : 'ew-resize';
          return;
        }
        if (this.drag) {
          const world = this.toWorld(sx, sy);
          const nx = snap(world.x - this.drag.dx), ny = snap(world.y - this.drag.dy);
          const cur = this.app.model.layout.get(this.drag.id);
          if (!cur || cur.x !== nx || cur.y !== ny) {
            this.app.model.setPos(this.drag.id, nx, ny);
            this.syncRoutes();
            this.redraw();
          }
          return;
        }
        if (!this.pending && !overPower && this.app.tool === 'select' && !this.app.inView()) {
          const wh = this.hitWireSegment(sx, sy);
          if (wh) {
            const pts = this.routes.get(wh.key);
            const a = pts && pts[wh.segIndex], b = pts && pts[wh.segIndex + 1];
            if (a && b) c.style.cursor = a.y === b.y ? 'ns-resize' : 'ew-resize';
          }
        }
        if (this.pending) {
          this.pending.cursor = snapPt(this.toWorld(sx, sy));
          this.hoverPort = this.hitPort(sx, sy, this.pending.from.dir === 'out' ? 'in' : 'out');
          this.redraw();
        }
      });

      window.addEventListener('mouseup', e => {
        /* Optional drag-release shortcut for a single orthogonal segment */
        if (this.pending && this.pending.nodes.length === 2) {
          const dist = Math.hypot(e.clientX - this.pending.downX, e.clientY - this.pending.downY);
          if (dist > 8) {
            const rect = c.getBoundingClientRect();
            const target = this.hitPort(e.clientX - rect.left, e.clientY - rect.top,
                                        this.pending.from.dir === 'out' ? 'in' : 'out');
            if (target) {
              const comp = this.app.model.components().find(x => x.id === target.id);
              const end = comp ? this.portWorldPos(comp, target.dir, target.port)
                               : snapPt(this.toWorld(e.clientX - rect.left, e.clientY - rect.top));
              this.tryConnect(this.pending.from, target,
                              orthoPath([...this.pending.nodes, end]));
              this.pending = null; this.hoverPort = null;
            }
          }
        }
        if (this.drag) this.app.scheduleLayoutSave();
        this.drag = null; this.pan = null;
        if (this.wireDrag) this.wireDrag = null;
        this.redraw();
      });

      c.addEventListener('wheel', e => {
        e.preventDefault();
        const rect = c.getBoundingClientRect();
        const sx = e.clientX - rect.left, sy = e.clientY - rect.top;
        const comp = this.hitComp(sx, sy);
        if (comp && comp.kind === KIND.SCREEN) {
          const p = this.toScreen(comp.pos.x, comp.pos.y), s = sizeOf(comp), z = this.view.zoom;
          const gx = p.x + 10 * z, gy = p.y + 22 * z;
          const gw = s.w * z - 20 * z, gh = s.h * z - 38 * z;
          if (sx >= gx && sx <= gx + gw && sy >= gy && sy <= gy + gh) {
            const text = this.app.api.screenText(comp.id);
            const pad = 4 * z;
            const maxLines = Math.max(1, Math.floor((gh - 2 * pad) / (Math.max(6, 9 * z) + 1.5)));
            const maxScroll = Math.max(0, text.split('\n').length - maxLines);
            const cur = this.screenScroll.get(comp.id) || 0;
            const next = Math.max(0, Math.min(maxScroll, cur + (e.deltaY < 0 ? 2 : -2)));
            this.screenScroll.set(comp.id, next);
            this.redraw();
            return;
          }
        }
        const wx = (sx - this.view.panX) / this.view.zoom;
        const wy = (sy - this.view.panY) / this.view.zoom;
        const z = Math.max(0.2, Math.min(2.5, this.view.zoom * (e.deltaY < 0 ? 1.12 : 0.89)));
        this.view.zoom = z;
        this.view.panX = sx - wx * z;
        this.view.panY = sy - wy * z;
        this.redraw();
      }, { passive: false });
      c.addEventListener('dblclick', e => {
        const rect = c.getBoundingClientRect();
        const comp = this.hitComp(e.clientX - rect.left, e.clientY - rect.top);
        if (!comp) return;
        if (this.app.api.hasSubcircuit(comp.id)) {
          this.app.openComponent(comp.id);
          return;
        }
        if (comp.kind !== KIND.BUF || this.app.inView()) return;
        const cur = this.app.api.input(comp.id, 0);
        this.app.api.setInput(comp.id, cur === SIG['1'] ? SIG['0'] : SIG['1']);
        this.app.onChange();
      });
      window.addEventListener('keydown', e => {
        if (['INPUT', 'TEXTAREA'].includes(document.activeElement.tagName)) return;
        if (e.key === 'Escape') { this.pending = null; this.hoverPort = null; this.redraw(); }
        if (this.app.keyboardActive && this.app.keyboardActive()) return;
        if ((e.key === 'Delete' || e.key === 'Backspace') && this.app.selected != null && !this.app.inView()) {
          this.app.api.removeComponent(this.app.selected);
          this.app.onSelect(null);
          this.app.onChange();
          e.preventDefault();
        }
        if (e.key === 'f' || e.key === 'F') this.fitView();
      });
      window.addEventListener('resize', () => this.resize());
    }

    hitWire(sx, sy) {
      const wires = this.app.model.wires();
      let best = -1, bestD = 10;
      wires.forEach((w, i) => {
        const pts = this.routes.get(wireKey(w));
        if (!pts) return;
        for (let k = 1; k < pts.length; k++) {
          const p = this.toScreen(pts[k - 1].x, pts[k - 1].y);
          const q = this.toScreen(pts[k].x, pts[k].y);
          const d = this.distToSegment(sx, sy, p.x, p.y, q.x, q.y);
          if (d < bestD) { bestD = d; best = i; }
        }
      });
      return best;
    }
    hitWireSegment(sx, sy) {
      const tol = Math.max(5, 7 * this.view.zoom);
      let best = null;
      this.app.model.wires().forEach((w, idx) => {
        const pts = this.routes.get(wireKey(w));
        if (!pts) return;
        for (let k = 0; k + 1 < pts.length; k++) {
          const a = pts[k], b = pts[k + 1];
          if (a.x !== b.x && a.y !== b.y) continue;
          const p = this.toScreen(a.x, a.y), q = this.toScreen(b.x, b.y);
          const d = this.distToSegment(sx, sy, p.x, p.y, q.x, q.y);
          if (d < tol && (!best || d < best.dist))
            best = { wireIndex: idx, key: wireKey(w), segIndex: k, dist: d };
        }
      });
      return best;
    }
    startWireDrag(hit, world) {
      const w = this.app.model.wires()[hit.wireIndex];
      if (!w) return false;
      const comps = new Map(this.app.model.components().map(c => [c.id, c]));
      const a = comps.get(w.src), b = comps.get(w.dst);
      const pts = this.routes.get(hit.key);
      if (!a || !b || !pts || pts.length < 2 ||
          hit.segIndex < 0 || hit.segIndex + 1 >= pts.length) return false;
      const start = this.portWorldPos(a, 'out', w.sp);
      const end = this.portWorldPos(b, 'in', w.dp);
      const sn = portNormal(a, 'out', w.sp), en = portNormal(b, 'in', w.dp);
      const ss = { x: start.x + sn.x * PORT_STUB, y: start.y + sn.y * PORT_STUB };
      const es = { x: end.x + en.x * PORT_STUB, y: end.y + en.y * PORT_STUB };
      const A = pts[hit.segIndex], B = pts[hit.segIndex + 1];
      this.wireDrag = {
        key: hit.key, wireIndex: hit.wireIndex, segIndex: hit.segIndex,
        src: w.src, sp: w.sp, dst: w.dst, dp: w.dp,
        horizontal: A.y === B.y, downWorld: { x: world.x, y: world.y },
        origPts: pts.map(p => ({ x: p.x, y: p.y })),
        start, end, sn, en, ss, es
      };
      return true;
    }
    updateWireDrag(world) {
      const d = this.wireDrag;
      if (!d) return;
      const pts = d.origPts, N = pts.length, i = d.segIndex;
      const A = pts[i], B = pts[i + 1];
      const coord = d.horizontal
        ? snap(A.y + (world.y - d.downWorld.y))
        : snap(A.x + (world.x - d.downWorld.x));
      let raw;
      if (N === 2) {
        if (d.horizontal)
          raw = [d.start, d.ss, { x: d.ss.x, y: coord },
                 { x: d.es.x, y: coord }, d.es, d.end];
        else
          raw = [d.start, d.ss, { x: coord, y: d.ss.y },
                 { x: coord, y: d.es.y }, d.es, d.end];
      } else if (i === 0) {
        if (d.horizontal)
          raw = [d.start, d.ss, { x: d.ss.x, y: coord },
                 { x: B.x, y: coord }, ...pts.slice(2)];
        else
          raw = [d.start, d.ss, { x: coord, y: d.ss.y },
                 { x: coord, y: B.y }, ...pts.slice(2)];
      } else if (i === N - 2) {
        if (d.horizontal)
          raw = [...pts.slice(0, N - 2), { x: A.x, y: coord },
                 { x: d.es.x, y: coord }, d.es, d.end];
        else
          raw = [...pts.slice(0, N - 2), { x: coord, y: A.y },
                 { x: coord, y: d.es.y }, d.es, d.end];
      } else {
        raw = pts.map(p => ({ x: p.x, y: p.y }));
        if (d.horizontal) {
          raw[i] = { x: pts[i].x, y: coord };
          raw[i + 1] = { x: pts[i + 1].x, y: coord };
        } else {
          raw[i] = { x: coord, y: pts[i].y };
          raw[i + 1] = { x: coord, y: pts[i + 1].y };
        }
      }
      const clean = validWirePath(raw, d.start, d.end, d.sn, d.en);
      if (!clean) return;
      /* Active dragged wire has priority; syncRoutes re-routes the others. */
      this.routes.set(d.key, clean);
      d.moved = true;
      this.syncRoutes();
      this.redraw();
    }
    distToSegment(px, py, x1, y1, x2, y2) {
      const dx = x2 - x1, dy = y2 - y1;
      const t = Math.max(0, Math.min(1, ((px - x1) * dx + (py - y1) * dy) / (dx * dx + dy * dy || 1)));
      return Math.hypot(px - (x1 + t * dx), py - (y1 + t * dy));
    }

    drawBody(ctx, c, x, y, w, h, z, info) {
      const bubble = hasBubble(c.kind) ? 5 * z : 0;
      const bodyW = w - bubble;
      ctx.fillStyle = '#1c2330';
      ctx.strokeStyle = c.id === this.app.selected ? '#58a6ff' : '#7d8590';
      ctx.lineWidth = (c.id === this.app.selected ? 2 : 1.3) * z;

      const trace = () => {
        ctx.beginPath();
        switch (c.kind) {
        case KIND.NAND:
        case KIND.AND: {
          const r = Math.min(h / 2, bodyW * 0.55);
          ctx.moveTo(x, y);
          ctx.lineTo(x + bodyW - r, y);
          ctx.arc(x + bodyW - r, y + h / 2, r, -Math.PI / 2, Math.PI / 2);
          ctx.lineTo(x, y + h);
          ctx.closePath();
          break;
        }
        case KIND.NOR:
        case KIND.XOR:
        case KIND.OR: {
          ctx.moveTo(x, y);
          ctx.quadraticCurveTo(x + bodyW * 0.45, y, x + bodyW, y + h / 2);
          ctx.quadraticCurveTo(x + bodyW * 0.45, y + h, x, y + h);
          ctx.quadraticCurveTo(x + bodyW * 0.25, y + h / 2, x, y);
          ctx.closePath();
          break;
        }
        case KIND.NOT:
        case KIND.BUF: {
          ctx.moveTo(x, y);
          ctx.lineTo(x + bodyW, y + h / 2);
          ctx.lineTo(x, y + h);
          ctx.closePath();
          break;
        }
        case KIND.DFF:
        case KIND.REG8:
        default:
          ctx.roundRect(x, y, w, h, 4 * z);
          break;
        }
      };
      trace(); ctx.fill(); ctx.stroke();

      if (c.kind === KIND.XOR) {
        ctx.beginPath();
        ctx.moveTo(x + 7 * z, y);
        ctx.quadraticCurveTo(x + bodyW * 0.25 + 7 * z, y + h / 2, x + 7 * z, y + h);
        ctx.stroke();
      }
      if (bubble) {
        ctx.beginPath();
        ctx.arc(x + bodyW + bubble, y + h / 2, bubble, 0, Math.PI * 2);
        ctx.fill(); ctx.stroke();
      }
      if (c.kind === KIND.DFF) {
        ctx.beginPath();
        ctx.moveTo(x + 9 * z, y + h - 12 * z);
        ctx.lineTo(x + 15 * z, y + h - 8 * z);
        ctx.lineTo(x + 9 * z, y + h - 4 * z);
        ctx.closePath(); ctx.stroke();
      }

      ctx.textAlign = 'center';
      if (c.kind === KIND.REG8) {
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(9, 13 * z)}px system-ui, sans-serif`;
        ctx.fillText('REG8', x + w / 2, y + h / 2 - 4 * z);
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText('D[7:0]', x + 24 * z, y + 14 * z);
        ctx.fillText('Q[7:0]', x + w - 24 * z, y + 14 * z);
        ctx.fillText(c.name, x + w / 2, y + h / 2 + 16 * z);
      } else if (c.kind === KIND.SCREEN) {
        /* CRT-style character display showing the attached CPU's OS console */
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 11 * z)}px system-ui, sans-serif`;
        ctx.fillText('SCREEN16', x + w / 2, y + 13 * z);
        const sx = x + 10 * z, sy = y + 22 * z;
        const sw = w - 20 * z, sh = h - 38 * z;
        ctx.fillStyle = '#050a07';
        ctx.fillRect(sx, sy, sw, sh);
        ctx.strokeStyle = '#30363d'; ctx.lineWidth = 1 * z;
        ctx.strokeRect(sx, sy, sw, sh);
        let text = '';
        try { text = this.app.api.screenText(c.id); } catch (_) {}
        const lines = text.split('\n');
        const fontPx = Math.max(6, 9 * z);
        const lineH = fontPx + 1.5;
        const pad = 4 * z;
        const maxLines = Math.max(1, Math.floor((sh - 2 * pad) / lineH));
        const maxCols = Math.max(8, Math.floor((sw - 14 * z - 2 * pad) / (fontPx * 0.62)));
        const maxScroll = Math.max(0, lines.length - maxLines);
        let scroll = this.screenScroll.get(c.id) || 0;
        scroll = Math.max(0, Math.min(maxScroll, scroll));
        this.screenScroll.set(c.id, scroll);
        const start = Math.max(0, lines.length - maxLines - scroll);
        ctx.save();
        ctx.beginPath(); ctx.rect(sx, sy, sw, sh); ctx.clip();
        ctx.fillStyle = '#56d364';
        ctx.font = `${fontPx}px ui-monospace, monospace`;
        ctx.textAlign = 'left';
        ctx.textBaseline = 'top';
        const visible = lines.slice(start, start + maxLines);
        visible.forEach((line, idx) => {
          ctx.fillText(line.slice(-maxCols), sx + pad, sy + pad + idx * lineH);
        });
        if (this.app.powered && !this.app.booting && !this.app.shuttingDown &&
            scroll === 0 && visible.length) {
          /* Ignore trailing empty lines so the cursor stays on the prompt line */
          let curIdx = visible.length - 1;
          while (curIdx > 0 && visible[curIdx] === '') curIdx--;
          const last = visible[curIdx].slice(-maxCols);
          const cx = sx + pad + last.length * (fontPx * 0.62);
          if (Math.floor(Date.now() / 450) % 2 === 0 &&
              cx + fontPx * 0.62 < sx + sw - 8 * z) {
            ctx.fillStyle = '#56d364';
            ctx.fillRect(cx, sy + pad + curIdx * lineH,
                         Math.max(3, fontPx * 0.55), fontPx + 1);
          }
        }
        if (maxScroll > 0) {
          const tx = sx + sw - 5 * z, ty = sy + 2 * z, th = sh - 4 * z;
          ctx.fillStyle = '#1c2330'; ctx.fillRect(tx, ty, 3 * z, th);
          const thumbH = Math.max(8 * z, th * maxLines / lines.length);
          const thumbY = ty + (th - thumbH) * (1 - scroll / maxScroll);
          ctx.fillStyle = '#3fb950'; ctx.fillRect(tx, thumbY, 3 * z, thumbH);
        }
        ctx.restore();
        ctx.textAlign = 'center';
        ctx.textBaseline = 'alphabetic';
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2 - 14 * z, y + h - 6 * z);
        this.drawPowerSwitch(ctx, c, !!this.app.powered);
      } else if (c.kind === KIND.NPU) {
        /* 2x2 INT4 PE tile array */
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 12 * z)}px system-ui, sans-serif`;
        ctx.fillText('NPU4 · INT4', x + w / 2, y + 14 * z);
        const cell = Math.min(w - 40 * z, h - 50 * z) / 2;
        const gx = x + (w - 2 * cell) / 2, gy = y + 24 * z;
        for (let i = 0; i < 2; i++) for (let j = 0; j < 2; j++) {
          const px = gx + i * cell + 3 * z, py = gy + j * cell + 3 * z;
          ctx.fillStyle = '#2a2118'; ctx.strokeStyle = info.color; ctx.lineWidth = 1.2 * z;
          ctx.fillRect(px, py, cell - 6 * z, cell - 6 * z);
          ctx.strokeRect(px, py, cell - 6 * z, cell - 6 * z);
          ctx.fillStyle = info.color;
          ctx.font = `${Math.max(7, 10 * z)}px monospace`;
          ctx.fillText('PE' + (i * 2 + j), px + (cell - 6 * z) / 2, py + (cell - 6 * z) / 2 + 3 * z);
        }
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2 - 14 * z, y + h - 6 * z);
        this.drawPowerSwitch(ctx, c, !!this.app.powered && !!this.app.xpuPower.npu);
      } else if (c.kind === KIND.GPU) {
        /* 4-lane INT4 SIMT array */
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 12 * z)}px system-ui, sans-serif`;
        ctx.fillText('GPU4 · INT4 SIMT', x + w / 2, y + 14 * z);
        const laneW = (w - 36 * z) / 4, laneH = Math.min(h - 58 * z, 70 * z);
        const gx = x + 18 * z, gy = y + 26 * z;
        for (let i = 0; i < 4; i++) {
          const px = gx + i * laneW + 2 * z;
          ctx.fillStyle = '#1b1529'; ctx.strokeStyle = info.color; ctx.lineWidth = 1.2 * z;
          ctx.fillRect(px, gy, laneW - 4 * z, laneH);
          ctx.strokeRect(px, gy, laneW - 4 * z, laneH);
          ctx.fillStyle = info.color;
          ctx.font = `${Math.max(7, 9 * z)}px monospace`;
          ctx.fillText('L' + i, px + (laneW - 4 * z) / 2, gy + laneH / 2 + 3 * z);
        }
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2 - 14 * z, y + h - 6 * z);
        this.drawPowerSwitch(ctx, c, !!this.app.powered && !!this.app.xpuPower.gpu);
      } else if (c.kind === KIND.FPGA) {
        /* Compound FPGA fabric block (LUT4 + FDCE + BRAM + REG16) */
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 11 * z)}px system-ui, sans-serif`;
        ctx.fillText('FPGA · LUT4/FF/BRAM', x + w / 2, y + 18 * z);
        const bx = x + 16 * z, by = y + 30 * z;
        const bw = w - 32 * z, bh = h - 62 * z;
        ctx.strokeStyle = '#ffa657'; ctx.lineWidth = 1.4 * z;
        ctx.strokeRect(bx, by, bw, bh);
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillStyle = '#8b949e';
        const cells = [['LUT0', 0, 0], ['LUT1', 1, 0], ['LUT2', 2, 0], ['LUT3', 3, 0],
                       ['BRAM', 0, 1], ['REG16', 2, 1]];
        const cw = bw / 4, ch = bh / 2;
        for (const [lbl, col, row] of cells) {
          const rx = bx + col * cw, ry = by + row * ch;
          if (Math.abs((lbl === 'REG16' ? 2 : col) - col) < 2) {
            ctx.strokeStyle = '#444c56'; ctx.strokeRect(rx + 2 * z, ry + 2 * z,
              (lbl === 'BRAM' ? 2 : 1) * cw - 4 * z, ch - 4 * z);
            ctx.fillStyle = '#ffa657';
            ctx.fillText(lbl, rx + (lbl === 'BRAM' ? cw : cw / 2), ry + ch / 2 + 3 * z);
          }
        }
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2 - 14 * z, y + h - 6 * z);
        this.drawPowerSwitch(ctx, c, !!this.app.powered && !!this.app.xpuPower.fpga);
      } else if (c.kind === KIND.TSU) {
        /* 8-p-bit Ising / Boltzmann sampler */
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 11 * z)}px system-ui, sans-serif`;
        ctx.fillText('TSU · 8 p-bits', x + w / 2, y + 16 * z);
        const px0 = x + 18 * z, py0 = y + 30 * z;
        const cw = (w - 36 * z) / 4, ch = (h - 54 * z) / 2;
        for (let i = 0; i < 8; i++) {
          const px = px0 + (i % 4) * cw + cw / 2, py = py0 + Math.floor(i / 4) * ch + ch / 2;
          ctx.beginPath();
          ctx.arc(px, py, Math.min(cw, ch) * 0.32, 0, Math.PI * 2);
          ctx.fillStyle = '#2a1f2a'; ctx.fill();
          ctx.strokeStyle = info.color; ctx.lineWidth = 1.2 * z; ctx.stroke();
          ctx.fillStyle = info.color;
          ctx.font = `${Math.max(7, 9 * z)}px monospace`;
          ctx.fillText('p' + i, px, py + 3 * z);
        }
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2 - 14 * z, y + h - 6 * z);
        this.drawPowerSwitch(ctx, c, !!this.app.powered && !!this.app.xpuPower.tsu);
      } else if (c.kind === KIND.QPU) {
        /* 2-qubit quantum processor */
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 11 * z)}px system-ui, sans-serif`;
        ctx.fillText('QPU · 2 qubits', x + w / 2, y + 16 * z);
        const cx = x + w / 2, cy = y + 74 * z;
        ctx.strokeStyle = info.color; ctx.lineWidth = 1.2 * z;
        ctx.beginPath(); ctx.arc(cx - 46 * z, cy, 26 * z, 0, Math.PI * 2); ctx.stroke();
        ctx.beginPath(); ctx.arc(cx + 46 * z, cy, 26 * z, 0, Math.PI * 2); ctx.stroke();
        ctx.beginPath(); ctx.moveTo(cx - 26 * z, cy); ctx.lineTo(cx + 26 * z, cy); ctx.stroke();
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText('q0', cx - 46 * z, cy + 3 * z);
        ctx.fillText('q1', cx + 46 * z, cy + 3 * z);
        ctx.fillText('|00> |01> |10> |11>', cx, y + 124 * z);
        ctx.fillText(c.name, x + w / 2 - 14 * z, y + h - 6 * z);
        this.drawPowerSwitch(ctx, c, !!this.app.powered && !!this.app.xpuPower.qpu);
      } else if (c.kind === KIND.FABRIC) {
        /* Programmable FPGA fabric: 8 LUT4+FDCE tiles in a 4x2 array */
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 11 * z)}px system-ui, sans-serif`;
        ctx.fillText('FPGA FABRIC · 8 LUT4+FDCE', x + w / 2, y + 16 * z);
        const bx = x + 14 * z, by = y + 26 * z;
        const bw = w - 28 * z, bh = h - 50 * z;
        const tw = bw / 4, th = bh / 2;
        for (let t = 0; t < 8; t++) {
          const rx = bx + (t % 4) * tw, ry = by + Math.floor(t / 4) * th;
          ctx.fillStyle = '#12202e'; ctx.strokeStyle = '#444c56'; ctx.lineWidth = 1 * z;
          ctx.fillRect(rx + 2 * z, ry + 2 * z, tw - 4 * z, th - 4 * z);
          ctx.strokeRect(rx + 2 * z, ry + 2 * z, tw - 4 * z, th - 4 * z);
          ctx.fillStyle = '#79c0ff';
          ctx.font = `${Math.max(7, 9 * z)}px monospace`;
          ctx.fillText('T' + t, rx + tw / 2, ry + th / 2 + 3 * z);
        }
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2 - 14 * z, y + h - 10 * z);
      } else if (c.kind === KIND.DFF) {
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(8, 11 * z)}px system-ui, sans-serif`;
        ctx.fillText('DFF', x + w / 2, y + h / 2 - 1 * z);
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2, y + h - 5 * z);
      } else if (c.kind === KIND.CPU16) {
        /* Keep central CPU16 untouched; add small bus/code labels around it */
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(5, 7 * z)}px ui-monospace, monospace`;
        ctx.textAlign = 'left';
        ctx.fillText('OHL-16', x + 12 * z, y + 16 * z);
        ctx.textAlign = 'right';
        ctx.fillText('16-bit', x + w - 12 * z, y + 16 * z);
        ctx.textAlign = 'left';
        ['R0', 'R1', 'R2', 'R3'].forEach((t, i) =>
          ctx.fillText(t, x + 12 * z, y + 44 * z + i * 13 * z));
        ctx.textAlign = 'right';
        ['NPU', 'GPU', 'FPGA', 'TSU', 'QPU'].forEach((t, i) =>
          ctx.fillText(t, x + w - 12 * z, y + 44 * z + i * 11 * z));
        ctx.textAlign = 'center';
        ctx.fillText('BIOS · TRAP 0–28', x + w / 2, y + h - 20 * z);
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(9, 13 * z)}px system-ui, sans-serif`;
        ctx.fillText(info.symbol, x + w / 2, y + h / 2 + 2 * z);
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2, y + h / 2 + 16 * z);
      } else if (c.kind >= 20) {
        ctx.fillStyle = info.color;
        ctx.font = `bold ${Math.max(9, 13 * z)}px system-ui, sans-serif`;
        ctx.fillText(info.symbol, x + w / 2, y + h / 2 + 2 * z);
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + w / 2, y + h / 2 + 16 * z);
      } else {
        ctx.fillStyle = '#8b949e';
        ctx.font = `${Math.max(7, 9 * z)}px monospace`;
        ctx.fillText(c.name, x + bodyW * 0.42, y + h + 11 * z);
      }
      if (this.app.api && this.app.api.hasSubcircuit(c.id)) {
        /* Small drill-down badge: double-click this block to inspect its gates */
        const bx = x + w - 12 * z, by = y + 5 * z, bs = 7 * z;
        ctx.strokeStyle = '#58a6ff'; ctx.lineWidth = 1.2 * z;
        ctx.strokeRect(bx - bs, by, bs, bs);
        ctx.strokeRect(bx - bs + 2 * z, by - 2 * z, bs, bs);
      }
    }

    drawPolyline(ctx, pts, color, width, dashed = false) {
      if (!pts || pts.length < 2) return;
      ctx.strokeStyle = color;
      ctx.lineWidth = width;
      ctx.lineJoin = 'miter';
      if (dashed) ctx.setLineDash([5, 4]);
      ctx.beginPath();
      const first = this.toScreen(pts[0].x, pts[0].y);
      ctx.moveTo(first.x, first.y);
      for (let i = 1; i < pts.length; i++) {
        const q = this.toScreen(pts[i].x, pts[i].y);
        ctx.lineTo(q.x, q.y);
      }
      ctx.stroke();
      if (dashed) ctx.setLineDash([]);
    }

    drawPolylineExclusive(ctx, pts, color, width, taken) {
      if (!pts || pts.length < 2) return;
      for (let i = 0; i + 1 < pts.length; i++) {
        const a = pts[i], b = pts[i + 1];
        if (a.x !== b.x && a.y !== b.y) continue;
        const horiz = a.y === b.y;
        const fixed = horiz ? a.y : a.x;
        const lo = horiz ? Math.min(a.x, b.x) : Math.min(a.y, b.y);
        const hi = horiz ? Math.max(a.x, b.x) : Math.max(a.y, b.y);
        if (lo === hi) continue;
        const lineKey = (horiz ? 'H,' : 'V,') + fixed;
        let list = taken.get(lineKey);
        if (!list) { list = []; taken.set(lineKey, list); }
        let pieces = [[lo, hi]];
        for (const t of list) {
          const next = [];
          for (const [p0, p1] of pieces) {
            if (t.hi <= p0 || t.lo >= p1) next.push([p0, p1]);
            else {
              if (t.lo > p0) next.push([p0, t.lo]);
              if (t.hi < p1) next.push([t.hi, p1]);
            }
          }
          pieces = next;
          if (!pieces.length) break;
        }
        for (const [p0, p1] of pieces) {
          if (p1 <= p0) continue;
          const q0 = horiz ? { x: p0, y: fixed } : { x: fixed, y: p0 };
          const q1 = horiz ? { x: p1, y: fixed } : { x: fixed, y: p1 };
          this.drawPolyline(ctx, [q0, q1], color, width);
        }
        list.push({ lo, hi });
      }
    }

    redraw() {
      const ctx = this.ctx;
      ctx.clearRect(0, 0, this.w, this.h);
      const z = this.view.zoom;
      const colorOf = sig => {
        const name = sig === SIG['1'] ? '--sig1' : sig === SIG['0'] ? '--sig0'
                   : sig === SIG.X ? '--sigX' : '--sigZ';
        return getComputedStyle(document.documentElement).getPropertyValue(name).trim() || '#d29922';
      };

      /* Grid: dots only at intersections, so wires stay clearly visible */
      const minor = GRID * z;
      if (minor >= 8) {
        const x0 = Math.ceil(-this.view.panX / minor);
        const x1 = Math.floor((this.w - this.view.panX) / minor);
        const y0 = Math.ceil(-this.view.panY / minor);
        const y1 = Math.floor((this.h - this.view.panY) / minor);
        for (let ix = x0; ix <= x1; ix++) {
          const x = Math.round(this.view.panX + ix * minor);
          for (let iy = y0; iy <= y1; iy++) {
            const y = Math.round(this.view.panY + iy * minor);
            const major = (ix % 5 === 0 && iy % 5 === 0);
            ctx.fillStyle = major ? '#3c4657' : '#2a3240';
            const r = major ? 2 : 1;
            ctx.fillRect(x - r, y - r, r * 2, r * 2);
          }
        }
      }

      this.ensureRoutes();
      const comps = this.app.model.components();
      const byId = new Map(comps.map(c => [c.id, c]));
      const snap = this.app.snapshot;

      /* Orthogonal wires, colored by their driving signal; any shared
       * port-lead overlap is drawn once so parallel wires never double-draw. */
      const taken = new Map();
      for (const w of this.app.model.wires()) {
        const a = byId.get(w.src);
        if (!a) continue;
        const sig = snap && snap.states.has(w.src) ? snap.states.get(w.src).out[w.sp] : SIG.X;
        this.drawPolylineExclusive(ctx, this.routes.get(wireKey(w)),
                                   colorOf(sig), 2 * Math.max(0.6, z), taken);
      }

      /* Pending wire: committed bends + orthogonal preview to snapped cursor */
      if (this.pending) {
        const pts = simplifyOrtho(this.pending.nodes);
        this.drawPolyline(ctx, pts, '#58a6ff', 2, true);
        const last = pts[pts.length - 1];
        const preview = orthoProject(last, this.pending.cursor);
        if (preview.x !== last.x || preview.y !== last.y)
          this.drawPolyline(ctx, [last, preview], '#58a6ff', 2, true);
        const cur = this.toScreen(preview.x, preview.y);
        ctx.strokeStyle = '#58a6ff'; ctx.lineWidth = 1.5;
        ctx.beginPath(); ctx.arc(cur.x, cur.y, 4, 0, Math.PI * 2); ctx.stroke();
      }
      if (this.hoverPort) {
        ctx.strokeStyle = '#58a6ff'; ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.arc(this.hoverPort.x, this.hoverPort.y, Math.max(7, 8 * z), 0, Math.PI * 2);
        ctx.stroke();
      }

      /* Components and grid-aligned ports */
      for (const c of comps) {
        const p = this.toScreen(c.pos.x, c.pos.y);
        const s = sizeOf(c);
        const info = partInfo(c.kind);
        const st = snap && snap.states.get(c.id);
        this.drawBody(ctx, c, p.x, p.y, s.w * z, s.h * z, z, info);

        const dense = c.nIn > 24 || c.nOut > 24;
        const pr = dense ? Math.max(1, 1.4 * z) : Math.max(3, R * z);
        const drawPort = (dir, port) => {
          const q = this.portPos(c, dir, port);
          const val = st ? st[dir][port] : SIG.X;
          ctx.fillStyle = colorOf(val);
          ctx.beginPath(); ctx.arc(q.x, q.y, pr, 0, Math.PI * 2); ctx.fill();
          ctx.strokeStyle = '#0b0f14'; ctx.lineWidth = dense ? 0.4 : 1; ctx.stroke();
        };
        for (let i = 0; i < c.nIn; i++) drawPort('in', i);
        for (let i = 0; i < c.nOut; i++) drawPort('out', i);
      }
    }
  }

  Editor.GRID = GRID;
  Editor.sizeOf = sizeOf;
  Editor.snap = snap;
  Editor.snapPt = snapPt;
  Editor.wireKey = wireKey;
  Editor.orthoPath = orthoPath;
  global.Editor = Editor;
})(window);
