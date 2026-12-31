/* Trace/inspector dashboard: primary input controls, component & wire tables,
 * and a per-cycle waveform canvas for pinned signals. */
(function (global) {
  'use strict';
  const { KIND, SIG } = global.Ohl;
  const { partInfo, sigClass, sigChar } = global.Model;

  const MAX_HISTORY = 80;

  class Dashboard {
    constructor(app) {
      this.app = app;
      this.traces = [];    // [{id, port, name}]
      this.history = [];   // [ Map<"id:port", sig> ]
      this.waveCanvas = document.getElementById('waveform');
      this.waveCtx = this.waveCanvas.getContext('2d');
      document.getElementById('btn-clear-traces').onclick = () => this.clearTraces();
    }

    addTrace(id, port = 0) {
      if (this.traces.some(t => t.id === id && t.port === port)) return;
      if (this.traces.length >= 8) this.traces.shift();
      this.traces.push({ id, port, name: this.app.api.name(id) });
      this.drawWaveform();
    }
    clearTraces() { this.traces = []; this.history = []; this.drawWaveform(); }
    resizeWaveform() {
      const rect = this.waveCanvas.getBoundingClientRect();
      const w = Math.max(160, Math.round(rect.width || 340));
      const h = Math.max(60, Math.round(rect.height || 220));
      if (this.waveCanvas.width !== w) this.waveCanvas.width = w;
      if (this.waveCanvas.height !== h) this.waveCanvas.height = h;
    }

    record(snapshot) {
      const row = new Map();
      for (const t of this.traces) {
        const st = snapshot.states.get(t.id);
        row.set(t.id + ':' + t.port, st ? st.out[t.port] : SIG.X);
      }
      this.history.push(row);
      if (this.history.length > MAX_HISTORY) this.history.shift();
    }

    refresh(snapshot) {
      const api = this.app.api, cid = this.app.model.cid;
      const comps = this.app.model.components();
      const byId = new Map(comps.map(c => [c.id, c]));

      const rootCid = this.app.root ? this.app.root.cid : cid;
      document.getElementById('sb-cycles').textContent = 'cycles: ' + api.cycles(rootCid);
      document.getElementById('sb-parts').textContent = 'components: ' + comps.length;
      document.getElementById('sb-wires').textContent = 'wires: ' + api.wireCount(cid);
      document.getElementById('comp-count').textContent = '(' + comps.length + ')';
      document.getElementById('wire-count').textContent = '(' + api.wireCount(cid) + ')';

      /* Primary input toggles */
      const controls = document.getElementById('controls');
      controls.innerHTML = '';

      /* Compact CPU16 status only (OS output lives on the SCREEN16 canvas) */
      const cpu = comps.find(c => c.kind === KIND.CPU16);
      if (cpu) {
        const info = document.createElement('div');
        info.className = 'hint'; info.style.margin = '0 0 8px';
        info.textContent = `CPU16: PC=0x${api.cpu16Pc(cpu.id).toString(16).padStart(4,'0')}  ` +
          `instructions=${api.cpu16Instructions(cpu.id)}  cycles=${api.cpu16Cycles(cpu.id)}  ` +
          `halted=${api.cpu16Halted(cpu.id)}`;
        controls.appendChild(info);
      }

      const hasNpu = comps.some(c => c.kind === KIND.NPU);
      const hasGpu = comps.some(c => c.kind === KIND.GPU);
      if (!this.app.inView() && (hasNpu || hasGpu)) {
        const guide = document.createElement('div');
        guide.className = 'hint xpu-guide';
        guide.style.margin = '0 0 8px';
        guide.style.whiteSpace = 'pre-line';
        const cmds = [hasNpu ? 'matmul (NPU4)' : '', hasGpu ? 'gpumatmul (GPU4)' : '']
          .filter(Boolean).join(' or ');
        guide.textContent =
          'How to use NPU4 / GPU4:\n' +
          '1. Click ⏻ on the SCREEN16 bezel to boot the OS.\n' +
          '2. Click ⏻ on NPU4, GPU4, FPGA, TSU, or QPU — only ONE of the five ' +
          'XPUs can be powered on at a time (turning one on switches others off).\n' +
          '3. At the os> prompt type ' + cmds + ', then ENTER. ' +
          'The result prints on SCREEN16.\n' +
          'Use the FPGA / TSU sidebar tabs (or OHL> fpga/tsu commands) for ' +
          'their operations and annealing controls.\n' +
          'Type help at os> for all guest commands.';
        controls.appendChild(guide);
      }

      const inputs = this.app.inView() ? [] : comps.filter(c => c.kind === KIND.BUF);
      if (this.app.inView()) {
        const hint = document.createElement('p');
        hint.className = 'hint'; hint.style.margin = '4px 0 8px';
        hint.textContent = 'Read-only internal view — boundary inputs are driven by the parent block. ' +
          'Use Step / Run to watch live gate signals; double-click a child block to go deeper.';
        controls.appendChild(hint);
      }
      if (inputs.length) {
        const h = document.createElement('h4');
        h.textContent = 'Primary Inputs (click to toggle 0/1, or double-click on canvas)';
        controls.appendChild(h);
        for (const c of inputs.slice(0, 32)) {
          const sig = snapshot.states.get(c.id).in[0];
          const row = document.createElement('div');
          row.className = 'ctrl-row';
          const label = document.createElement('span');
          label.className = 'name'; label.textContent = c.name;
          const btn = document.createElement('button');
          btn.className = 'value-btn ' + sigClass(sig);
          btn.textContent = sigChar(sig);
          btn.onclick = () => {
            api.setInput(c.id, sig === SIG['1'] ? SIG['0'] : SIG['1']);
            this.app.onChange();
          };
          row.append(label, btn);
          controls.appendChild(row);
        }
        if (inputs.length > 32) {
          const more = document.createElement('div');
          more.className = 'hint';
          more.textContent = '… ' + (inputs.length - 32) + ' more inputs (use the OHL> terminal)';
          controls.appendChild(more);
        }
      }

      /* Component table */
      const list = document.getElementById('component-list');
      list.innerHTML = '';
      for (const c of comps) {
        const st = snapshot.states.get(c.id);
        const row = document.createElement('div');
        row.className = 'row' + (c.id === this.app.selected ? ' selected' : '');
        row.title = 'Double-click to pin output[0] to waveform';
        const id = document.createElement('span'); id.className = 'id'; id.textContent = '#' + c.id;
        const name = document.createElement('span'); name.className = 'name'; name.textContent = c.name;
        const kind = document.createElement('span'); kind.className = 'kind'; kind.textContent = partInfo(c.kind).label;
        row.append(id, name, kind);
        for (const s of st.in) {
          const chip = document.createElement('span');
          chip.className = 'chip ' + sigClass(s); chip.textContent = sigChar(s);
          row.appendChild(chip);
        }
        if (st.in.length && st.out.length) {
          const arrow = document.createElement('span'); arrow.textContent = '→'; arrow.className = 'kind';
          row.appendChild(arrow);
        }
        for (const s of st.out) {
          const chip = document.createElement('span');
          chip.className = 'chip ' + sigClass(s); chip.textContent = sigChar(s);
          row.appendChild(chip);
        }
        if (api.hasSubcircuit(c.id)) {
          const open = document.createElement('button');
          open.className = 'open-btn'; open.textContent = '⤢ open';
          open.title = 'Inspect internal subcircuit';
          open.onclick = e => { e.stopPropagation(); this.app.openComponent(c.id); };
          row.appendChild(open);
        }
        row.onclick = () => this.app.onSelect(c.id);
        row.ondblclick = () => this.addTrace(c.id, 0);
        list.appendChild(row);
      }

      /* Wire table */
      const wlist = document.getElementById('wire-list');
      wlist.innerHTML = '';
      for (const w of this.app.model.wires()) {
        const a = byId.get(w.src), b = byId.get(w.dst);
        if (!a || !b) continue;
        const sig = snapshot.states.get(w.src).out[w.sp];
        const row = document.createElement('div');
        row.className = 'row';
        const desc = document.createElement('span');
        desc.className = 'name';
        desc.textContent = `${a.name}[${w.sp}] → ${b.name}[${w.dp}]`;
        const chip = document.createElement('span');
        chip.className = 'chip ' + sigClass(sig); chip.textContent = sigChar(sig);
        const del = document.createElement('button');
        del.textContent = '✕'; del.title = 'Remove wire';
        del.onclick = (e) => { e.stopPropagation(); api.removeWire(cid, w.index); this.app.onChange(); };
        row.append(desc, chip, del);
        wlist.appendChild(row);
      }

      /* Selection status */
      document.getElementById('sb-selection').textContent = this.app.selected
        ? 'selected: #' + this.app.selected + ' ' + api.name(this.app.selected) : '';
      this.drawWaveform();
    }

    drawWaveform() {
      this.resizeWaveform();
      const ctx = this.waveCtx;
      const w = this.waveCanvas.width, h = this.waveCanvas.height;
      ctx.clearRect(0, 0, w, h);
      ctx.fillStyle = '#0b0f14'; ctx.fillRect(0, 0, w, h);
      const labelW = 96, top = 22, rowH = 26;
      if (!this.traces.length) {
        ctx.fillStyle = '#8b949e'; ctx.font = '12px system-ui';
        ctx.fillText('No pinned signals yet', 10, 24);
        return;
      }
      ctx.strokeStyle = '#30363d';
      for (let c = 0; c <= MAX_HISTORY; c += 20) {
        const x = labelW + (c / MAX_HISTORY) * (w - labelW - 8);
        ctx.beginPath(); ctx.moveTo(x, top); ctx.lineTo(x, h - 18); ctx.stroke();
        ctx.fillStyle = '#8b949e'; ctx.font = '10px monospace';
        ctx.fillText(String(c), x + 2, h - 5);
      }
      this.traces.forEach((t, idx) => {
        const y = top + idx * rowH;
        const low = y + rowH - 5, high = y + 3;
        ctx.fillStyle = '#8b949e'; ctx.font = '10px monospace';
        ctx.fillText(`${t.name}[${t.port}]`, 6, y + rowH / 2 + 3);
        const key = t.id + ':' + t.port;
        const n = this.history.length;
        const dx = (w - labelW - 8) / MAX_HISTORY;
        const startX = labelW + (MAX_HISTORY - n) * dx;
        for (let i = 0; i < n; i++) {
          const sig = this.history[i].get(key);
          const color = getComputedStyle(document.documentElement).getPropertyValue('--' + sigClass(sig)).trim();
          const x = startX + i * dx;
          ctx.fillStyle = color;
          const cy = sig === SIG['1'] ? high : (sig === SIG['0'] ? low : (high + low) / 2 - 3);
          ctx.fillRect(x, cy, Math.max(1, dx), sig === SIG['1'] || sig === SIG['0'] ? 4 : 6);
          if (i > 0) {
            const prev = this.history[i - 1].get(key);
            if (prev !== sig) {
              ctx.strokeStyle = color; ctx.beginPath();
              ctx.moveTo(x, prev === SIG['1'] ? high + 4 : low);
              ctx.lineTo(x, sig === SIG['1'] ? high : low + 4);
              ctx.stroke();
            }
          }
        }
      });
    }
  }

  global.Dashboard = Dashboard;
})(window);
