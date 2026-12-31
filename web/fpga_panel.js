/* Sidebar FPGA tab: instructions + live controls for compound FPGA block(s). */
(function (global) {
  'use strict';
  const { KIND, SIG } = global.Ohl;

  function num(sel) {
    const el = document.getElementById(sel);
    const v = Number((el && el.value || '').trim());
    return Number.isInteger(v) ? v : NaN;
  }
  function hex(v, width = 4) {
    return '0x' + (Number(v) >>> 0).toString(16).toUpperCase().padStart(width, '0');
  }

  class FpgaPanel {
    constructor(app) {
      this.app = app;
      this.lastRead = null;
      this.lastExec = null;
      const bind = (id, fn) => {
        const el = document.getElementById(id);
        if (el) el.onclick = () => this.safe(fn);
      };
      bind('fpga-btn-lut', () => {
        const id = this.targetId(); if (!id) return;
        const table = num('fpga-lut');
        if (!Number.isInteger(table) || table < 0 || table > 0xFFFF) throw new Error('LUT table must be 0..0xFFFF');
        this.app.api.fpgaLoadW(id, table);
        this.app.log('FPGA LUT table = ' + hex(table), 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-write', () => {
        const id = this.targetId(); if (!id) return;
        const addr = num('fpga-addr'), word = num('fpga-word');
        if (!Number.isInteger(addr) || addr < 0 || addr > 255) throw new Error('BRAM addr 0..255');
        if (!Number.isInteger(word) || word < 0 || word > 0xFFFF) throw new Error('Word 0..0xFFFF');
        this.app.api.fpgaWrite(id, addr, word);
        this.app.log('FPGA BRAM[' + addr + '] = ' + hex(word), 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-loada', () => {
        const id = this.targetId(); if (!id) return;
        const word = num('fpga-word');
        if (!Number.isInteger(word) || word < 0 || word > 0xFFFF) throw new Error('Word 0..0xFFFF');
        const ptr = this.app.api.fpgaWrPtr(id);
        this.app.api.fpgaLoadA(id, word);
        this.app.log('FPGA load_a @ ' + ptr + ' = ' + hex(word), 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-exec', () => {
        const id = this.targetId(); if (!id) return;
        const addr = num('fpga-addr');
        if (!Number.isInteger(addr) || addr < 0 || addr > 255) throw new Error('Exec addr 0..255');
        this.lastExec = this.app.api.fpgaExec(id, addr);
        this.app.log('FPGA exec @ ' + addr + ' -> result ' + this.lastExec, 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-read', () => {
        const id = this.targetId(); if (!id) return;
        const addr = num('fpga-addr');
        if (!Number.isInteger(addr) || addr < 0 || addr > 255) throw new Error('Read addr 0..255');
        this.lastRead = this.app.api.fpgaRead(id, addr);
        this.app.log('FPGA BRAM[' + addr + '] = ' + hex(this.lastRead), 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-clear', () => {
        const id = this.targetId(); if (!id) return;
        this.app.api.fpgaClear(id);
        this.lastRead = this.lastExec = null;
        this.app.log('FPGA cleared (write pointer=0, result=0)', 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-prog-adder', () => {
        const id = this.targetId(); if (!id) return;
        const api = this.app.api;
        api.fpgaResetConfig(id);
        api.fpgaSetLutTable(id, 0, 0x6996);
        api.fpgaSetLutTable(id, 1, 0x00E8);
        for (let t = 0; t < 2; t++) {
          for (let k = 0; k < 3; k++) api.fpgaSetLutIn(id, t, k, k);
          api.fpgaSetLutIn(id, t, 3, 88);
        }
        for (let b = 0; b < 4; b++) api.fpgaSetOutBit(id, b, 88);
        api.fpgaSetOutBit(id, 0, 84);
        api.fpgaSetOutBit(id, 1, 85);
        this.app.log('FPGA programmed: full adder (data in0..2; result bits: sum, carry)', 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-prog-counter', () => {
        const id = this.targetId(); if (!id) return;
        const api = this.app.api;
        api.fpgaResetConfig(id);
        for (let t = 0; t < 2; t++) {
          api.fpgaSetLutTable(id, t, 0x5555);
          for (let k = 0; k < 4; k++) api.fpgaSetLutIn(id, t, k, 88);
        }
        api.fpgaSetLutIn(id, 0, 0, 16);
        api.fpgaSetLutIn(id, 1, 0, 17);
        api.fpgaSetFfD(id, 0, 84); api.fpgaSetFfD(id, 1, 85);
        api.fpgaSetFfCe(id, 0, 89); api.fpgaSetFfCe(id, 1, 16);
        api.fpgaSetFfClr(id, 0, 0); api.fpgaSetFfClr(id, 1, 0);
        for (let b = 0; b < 4; b++) api.fpgaSetOutBit(id, b, 88);
        api.fpgaSetOutBit(id, 0, 16);
        api.fpgaSetOutBit(id, 1, 17);
        api.fpgaForceFf(id, 0, SIG['0']);
        api.fpgaForceFf(id, 1, SIG['0']);
        this.app.log('FPGA programmed: 2-bit counter (result bits Q0,Q1; in0=clear)', 'ok');
        this.app.onChange();
      });
      bind('fpga-btn-prog-reset', () => {
        const id = this.targetId(); if (!id) return;
        this.app.api.fpgaResetConfig(id);
        this.app.log('FPGA config reset to legacy nibble mode', 'ok');
        this.app.onChange();
      });
      const sel = document.getElementById('fpga-target');
      if (sel) sel.onchange = () => this.refresh();
    }

    safe(fn) {
      try { fn(); } catch (e) { this.app.log('FPGA: ' + e.message, 'err'); this.refresh(); }
    }

    fpgaComponents() {
      if (!this.app.model) return [];
      return this.app.model.components().filter(c => c.kind === KIND.FPGA);
    }
    targetId() {
      const sel = document.getElementById('fpga-target');
      if (!sel) return null;
      const n = Number(sel.value);
      return Number.isInteger(n) && n > 0 ? n : null;
    }

    refresh() {
      const sel = document.getElementById('fpga-target');
      const status = document.getElementById('fpga-status');
      if (!sel || !status) return;
      const comps = this.fpgaComponents();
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
        status.textContent = 'No FPGA block in this circuit — load the complete CPU+SCREEN+NPU+GPU+FPGA circuit.';
        return;
      }
      const id = this.targetId();
      if (!id) return;
      const api = this.app.api;
      const table = api.fpgaTable(id), wp = api.fpgaWrPtr(id);
      const res = api.fpgaResult(id), done = api.fpgaDone(id);
      status.innerHTML = '';
      const add = t => {
        const d = document.createElement('div');
        d.textContent = t;
        status.appendChild(d);
      };
      const sc = s => (s === SIG['1'] ? '1' : s === SIG['0'] ? '0' : s === SIG['X'] ? 'X' : 'Z');
      const ffs = Array.from({ length: 4 }, (_, k) => sc(api.fpgaFfValue(id, k))).join('');
      add('Table: ' + hex(table) + ' · write ptr: ' + wp + ' · result: ' + res + ' · done: ' + done);
      add('Fabric FF Q0..3: ' + ffs + ' · fabric result: ' + api.fpgaEvalResult(id));
      if (this.lastExec != null) add('Last exec result: ' + this.lastExec + ' (nibble)');
      if (this.lastRead != null) add('Last BRAM read: ' + hex(this.lastRead));
    }
  }

  global.FpgaPanel = FpgaPanel;
})(window);
