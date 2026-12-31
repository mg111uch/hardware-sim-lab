/* Sidebar TSU tab: p-bit Ising/annealing instructions + controls. */
(function (global) {
  'use strict';
  const { KIND } = global.Ohl;

  function parseNum(sel) {
    const el = document.getElementById(sel);
    const text = (el && el.value || '').trim();
    const v = Number(text);
    return Number.isInteger(v) ? v : NaN;
  }
  function bits(mask) {
    return Array.from({ length: 8 }, (_, i) => ((mask >> i) & 1) ? '+1' : '-1').join(' ');
  }

  class TsuPanel {
    constructor(app) {
      this.app = app;
      const bind = (id, fn) => {
        const el = document.getElementById(id);
        if (el) el.onclick = () => this.safe(fn);
      };
      bind('tsu-btn-preset', () => {
        const id = this.targetId(); if (!id) throw new Error('no TSU block');
        const api = this.app.api;
        api.tsuClear(id);
        for (let i = 0; i < 16; i++) api.tsuLoadW(id, 0x1111);
        api.tsuLoadA(id, 0);
        api.tsuLoadA(id, 0);
        this.app.log('TSU: loaded ferromagnetic preset (J=+1 all-to-all)', 'ok');
        this.app.onChange();
      });
      bind('tsu-btn-seed', () => {
        const id = this.targetId(); if (!id) throw new Error('no TSU block');
        const seed = parseNum('tsu-seed');
        if (!Number.isFinite(seed)) throw new Error('seed must be integer');
        this.app.api.tsuSetSeed(id, seed);
        this.app.log('TSU seed = ' + (seed >>> 0), 'ok');
        this.app.onChange();
      });
      bind('tsu-btn-run', () => {
        const id = this.targetId(); if (!id) throw new Error('no TSU block');
        const sweeps = parseNum('tsu-sweeps');
        const b0 = parseNum('tsu-beta0'), b1 = parseNum('tsu-beta1');
        if (!Number.isInteger(sweeps) || sweeps < 1 || sweeps > 255)
          throw new Error('sweeps must be 1..255');
        if (!Number.isInteger(b0) || !Number.isInteger(b1) ||
            b0 < 1 || b0 > 255 || b1 < 1 || b1 > 255)
          throw new Error('beta_q4 must be 1..255');
        const state = this.app.api.tsuRun(id, sweeps, b0, b1);
        this.app.log('TSU anneal ' + sweeps + ' sweeps: state=' +
                     state.toString(16).padStart(2, '0') +
                     ' energy=' + this.app.api.tsuEnergy(id), 'ok');
        this.app.onChange();
      });
      bind('tsu-btn-clear', () => {
        const id = this.targetId(); if (!id) throw new Error('no TSU block');
        this.app.api.tsuClear(id);
        this.app.log('TSU cleared (J=0, h=0, state all -1)', 'ok');
        this.app.onChange();
      });
      const sel = document.getElementById('tsu-target');
      if (sel) sel.onchange = () => this.refresh();
    }

    safe(fn) {
      try { fn(); } catch (e) { this.app.log('TSU: ' + e.message, 'err'); this.refresh(); }
    }
    tsuComponents() {
      if (!this.app.model) return [];
      return this.app.model.components().filter(c => c.kind === KIND.TSU);
    }
    targetId() {
      const sel = document.getElementById('tsu-target');
      if (!sel) return null;
      const n = Number(sel.value);
      return Number.isInteger(n) && n > 0 ? n : null;
    }

    refresh() {
      const sel = document.getElementById('tsu-target');
      const status = document.getElementById('tsu-status');
      if (!sel || !status) return;
      const comps = this.tsuComponents();
      const cur = sel.value;
      sel.innerHTML = '';
      for (const c of comps) {
        const opt = document.createElement('option');
        opt.value = String(c.id);
        opt.textContent = '#' + c.id + ' ' + c.name;
        sel.appendChild(opt);
      }
      if (comps.length) {
        if ([...sel.options].some(o => o.value === cur)) sel.value = cur;
      } else {
        status.textContent = 'No TSU block in this circuit — load the complete XPU circuit.';
        return;
      }
      const id = this.targetId();
      if (!id) return;
      const api = this.app.api;
      const state = api.tsuState(id), energy = api.tsuEnergy(id);
      const cycles = api.tsuCycles(id), seed = api.tsuSeed(id), done = api.tsuDone(id);
      status.innerHTML = '';
      const add = t => {
        const d = document.createElement('div');
        d.textContent = t;
        status.appendChild(d);
      };
      add('State: ' + state.toString(16).padStart(2, '0') + '  spins: ' + bits(state));
      add('Energy: ' + energy + ' · cycles: ' + cycles + ' · done: ' + done);
      add('Seed: ' + seed + ' (Q4 beta 16 = beta 1.0)');
    }
  }

  global.TsuPanel = TsuPanel;
})(window);
