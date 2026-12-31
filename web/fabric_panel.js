/* Sidebar Fabric tab: program one reusable FPGA fabric block with presets. */
(function (global) {
  'use strict';
  const { KIND, SIG } = global.Ohl;

  const ZERO = 24, ONE = 25, LUT = 8, FF = 16;

  function sigChar(s) {
    return s === SIG['1'] ? '1' : s === SIG['0'] ? '0' : s === SIG['X'] ? 'X' : 'Z';
  }

  class FabricPanel {
    constructor(app) {
      this.app = app;
      const bind = (id, fn) => {
        const el = document.getElementById(id);
        if (el) el.onclick = () => this.safe(fn);
      };
      bind('fabric-btn-adder', () => {
        const id = this.targetId(); if (!id) throw new Error('no FABRIC block');
        const api = this.app.api;
        api.fabricReset(id);
        api.fabricSetLut(id, 0, 0x6996); /* 3-input parity = sum */
        api.fabricSetLut(id, 1, 0x00E8); /* majority = carry */
        for (let t = 0; t < 2; t++) {
          for (let k = 0; k < 3; k++) api.fabricSetLutIn(id, t, k, k);
          api.fabricSetLutIn(id, t, 3, ZERO);
        }
        for (let o = 0; o < 8; o++) api.fabricSetOut(id, o, ZERO);
        api.fabricSetOut(id, 0, LUT + 0);
        api.fabricSetOut(id, 1, LUT + 1);
        this.app.log('FABRIC programmed: 1-bit full adder (sum=out0, carry=out1)', 'ok');
        this.app.onChange();
      });
      bind('fabric-btn-counter', () => {
        const id = this.targetId(); if (!id) throw new Error('no FABRIC block');
        const api = this.app.api;
        api.fabricReset(id);
        api.fabricSetLut(id, 0, 0x5555); /* NOT Q0 */
        api.fabricSetLut(id, 1, 0x5555); /* NOT Q1 */
        api.fabricSetLutIn(id, 0, 0, FF + 0);
        api.fabricSetLutIn(id, 1, 0, FF + 1);
        api.fabricSetFfD(id, 0, LUT + 0);
        api.fabricSetFfD(id, 1, LUT + 1);
        api.fabricSetFfCe(id, 0, ONE);
        api.fabricSetFfCe(id, 1, FF + 0);
        api.fabricSetFfClr(id, 0, 0);
        api.fabricSetFfClr(id, 1, 0);
        for (let o = 0; o < 8; o++) api.fabricSetOut(id, o, ZERO);
        api.fabricSetOut(id, 0, FF + 0);
        api.fabricSetOut(id, 1, FF + 1);
        api.fabricForceFf(id, 0, SIG['0']);
        api.fabricForceFf(id, 1, SIG['0']);
        this.app.log('FABRIC programmed: 2-bit counter (out0=Q0, out1=Q1; in0=clear)', 'ok');
        this.app.onChange();
      });
      bind('fabric-btn-reset', () => {
        const id = this.targetId(); if (!id) throw new Error('no FABRIC block');
        this.app.api.fabricReset(id);
        this.app.log('FABRIC reset to default passthrough', 'ok');
        this.app.onChange();
      });
      const sel = document.getElementById('fabric-target');
      if (sel) sel.onchange = () => this.refresh();
    }

    safe(fn) {
      try { fn(); } catch (e) { this.app.log('FABRIC: ' + e.message, 'err'); this.refresh(); }
    }
    fabricComponents() {
      if (!this.app.model) return [];
      return this.app.model.components().filter(c => c.kind === KIND.FABRIC);
    }
    targetId() {
      const sel = document.getElementById('fabric-target');
      if (!sel) return null;
      const n = Number(sel.value);
      return Number.isInteger(n) && n > 0 ? n : null;
    }

    refresh() {
      const sel = document.getElementById('fabric-target');
      const status = document.getElementById('fabric-status');
      if (!sel || !status) return;
      const comps = this.fabricComponents();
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
        status.textContent = 'No FABRIC block in this circuit — add one from palette or load demo.';
        return;
      }
      const id = this.targetId();
      if (!id) return;
      const api = this.app.api;
      const st = this.app.snapshot && this.app.snapshot.states.get(id);
      const outs = st ? st.out.map(sigChar).join('') : '????????';
      const luts = Array.from({ length: 8 }, (_, t) =>
        'T' + t + ':' + api.fabricGetLut(id, t).toString(16).padStart(4, '0')).join(' ');
      const ffs = Array.from({ length: 8 }, (_, t) =>
        sigChar(api.fabricGetFf(id, t))).join('');
      status.innerHTML = '';
      const add = t => {
        const d = document.createElement('div');
        d.textContent = t;
        status.appendChild(d);
      };
      add('Outputs out0..7: ' + outs);
      add('FF Q0..7: ' + ffs);
      add('LUTs: ' + luts);
    }
  }

  global.FabricPanel = FabricPanel;
})(window);
