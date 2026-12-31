/* Sidebar QPU tab: 2-qubit quantum processor presets/readout. */
(function (global) {
  'use strict';
  const { KIND } = global.Ohl;
  const LABELS = ['|00>', '|01>', '|10>', '|11>'];

  class QpuPanel {
    constructor(app) {
      this.app = app;
      const bind = (id, fn) => {
        const el = document.getElementById(id);
        if (el) el.onclick = () => this.safe(fn);
      };
      const id = () => {
        const sel = document.getElementById('qpu-target');
        const n = sel ? Number(sel.value) : NaN;
        if (!Number.isInteger(n) || n <= 0) throw new Error('no QPU block');
        return n;
      };
      const seed = () => Number(document.getElementById('qpu-seed').value) >>> 0;
      bind('qpu-btn-bell', () => {
        const i = id(); this.app.api.qpuBell(i);
        this.app.log('QPU prepared Bell state (H0, CNOT0->1)', 'ok'); this.app.onChange();
      });
      bind('qpu-btn-dj0', () => {
        const i = id(); const r = this.app.api.qpuDeutschJozsa(i, 0);
        this.app.log('QPU Deutsch-Jozsa constant result = ' + r, 'ok'); this.app.onChange();
      });
      bind('qpu-btn-dj1', () => {
        const i = id(); const r = this.app.api.qpuDeutschJozsa(i, 1);
        this.app.log('QPU Deutsch-Jozsa balanced result = ' + r, 'ok'); this.app.onChange();
      });
      bind('qpu-btn-grover', () => {
        const i = id();
        const m = Number(document.getElementById('qpu-marked').value) & 3;
        this.app.api.qpuSetSeed(i, seed());
        const r = this.app.api.qpuGrover2(i, m);
        this.app.log('QPU Grover marked=' + m + ' measured=' + r, 'ok'); this.app.onChange();
      });
      bind('qpu-btn-reset', () => {
        this.app.api.qpuReset(id()); this.app.log('QPU reset to |00>', 'ok'); this.app.onChange();
      });
      bind('qpu-btn-measure', () => {
        const i = id(); this.app.api.qpuSetSeed(i, seed());
        const r = this.app.api.qpuMeasure(i);
        this.app.log('QPU measured ' + LABELS[r], 'ok'); this.app.onChange();
      });
      bind('qpu-btn-h0', () => { this.app.api.qpuH(id(), 0); this.app.onChange(); });
      bind('qpu-btn-h1', () => { this.app.api.qpuH(id(), 1); this.app.onChange(); });
      bind('qpu-btn-x0', () => { this.app.api.qpuX(id(), 0); this.app.onChange(); });
      bind('qpu-btn-x1', () => { this.app.api.qpuX(id(), 1); this.app.onChange(); });
      bind('qpu-btn-z0', () => { this.app.api.qpuZ(id(), 0); this.app.onChange(); });
      bind('qpu-btn-z1', () => { this.app.api.qpuZ(id(), 1); this.app.onChange(); });
      bind('qpu-btn-cnot', () => { this.app.api.qpuCnot(id(), 0, 1); this.app.onChange(); });
      bind('qpu-btn-rz', () => { this.app.api.qpuRz(id(), 0, 4); this.app.onChange(); });
      bind('qpu-btn-seed', () => {
        const i = id(); this.app.api.qpuSetSeed(i, seed());
        this.app.log('QPU seed = ' + seed(), 'ok'); this.app.onChange();
      });
      const sel = document.getElementById('qpu-target');
      if (sel) sel.onchange = () => this.refresh();
    }

    safe(fn) {
      try { fn(); } catch (e) { this.app.log('QPU: ' + e.message, 'err'); this.refresh(); }
    }
    components() {
      return this.app.model ? this.app.model.components().filter(c => c.kind === KIND.QPU) : [];
    }
    refresh() {
      const sel = document.getElementById('qpu-target');
      const status = document.getElementById('qpu-status');
      if (!sel || !status) return;
      const comps = this.components();
      const cur = sel.value;
      sel.innerHTML = '';
      for (const c of comps) {
        const opt = document.createElement('option');
        opt.value = String(c.id); opt.textContent = '#' + c.id + ' ' + c.name;
        sel.appendChild(opt);
      }
      if (comps.length && [...sel.options].some(o => o.value === cur)) sel.value = cur;
      if (!comps.length) {
        status.textContent = 'No QPU block in this circuit — load circuit 15 (complete XPU circuit).';
        return;
      }
      const id = Number(sel.value);
      if (!Number.isInteger(id) || id <= 0) return;
      const api = this.app.api;
      const probs = [0, 1, 2, 3].map(s => api.qpuProbability(id, s));
      const pct = p => (p / 655.36).toFixed(1) + '%';
      const z0 = (api.qpuBlochZ(id, 0) / 16384).toFixed(3);
      const z1 = (api.qpuBlochZ(id, 1) / 16384).toFixed(3);
      const meas = api.qpuMeasured(id);
      const lines = [
        'Measured: ' + LABELS[meas] + ' · done=' + api.qpuDone(id),
        'Probabilities: ' + LABELS.map((l, s) => l + ' ' + pct(probs[s])).join('  '),
        'Bloch z: q0=' + z0 + '  q1=' + z1,
        'Amplitude |00>: ' + (api.qpuAmplitude(id, 0, 0) / 16384).toFixed(3) +
          (api.qpuAmplitude(id, 0, 1) >= 0 ? '+' : '') +
          (api.qpuAmplitude(id, 0, 1) / 16384).toFixed(3) + 'i'
      ];
      status.innerHTML = '';
      for (const line of lines) {
        const d = document.createElement('div');
        d.textContent = line;
        status.appendChild(d);
      }
    }
  }
  global.QpuPanel = QpuPanel;
})(window);
