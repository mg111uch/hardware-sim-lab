/* Stage 5 memory/disk hex viewer, boot cycle trace, and Load disk.img button. */
(function (global) {
  'use strict';
  const { KIND } = global.Ohl;

  class MemoryView {
    constructor(app) {
      this.app = app;
      this.mode = 'ram';
      this.block = 0;
      this.view = document.getElementById('mem-view');
      this.status = document.getElementById('mem-status');
      const blockSel = document.getElementById('mem-block');
      for (let b = 0; b < 16; b++) {
        const o = document.createElement('option');
        o.value = String(b); o.textContent = 'block ' + b;
        blockSel.appendChild(o);
      }
      blockSel.onchange = () => { this.block = Number(blockSel.value); this.refresh(); };
      const buttons = [['mem-ram', 'ram'], ['mem-disk', 'disk'], ['mem-trace', 'trace']];
      for (const [id, mode] of buttons) {
        document.getElementById(id).onclick = () => {
          this.mode = mode;
          buttons.forEach(([bid]) => document.getElementById(bid).classList.toggle('active', bid === id));
          blockSel.hidden = mode !== 'disk';
          this.refresh();
        };
      }
      blockSel.hidden = true;
      document.getElementById('btn-load-disk').onclick = () => this.loadDiskImage();
    }

    activeCpu() {
      return this.app.model && !this.app.inView()
        ? this.app.model.components().find(c => c.kind === KIND.CPU16) || null
        : null;
    }

    loadDiskImage() {
      const cpu = this.activeCpu(), api = this.app.api;
      if (!cpu) { this.app.log('Load a CPU16 circuit first', 'err'); return; }
      if (!global.OHL_OS_DISK_B64) { this.app.log('os_disk.js not loaded', 'err'); return; }
      try {
        const bin = atob(global.OHL_OS_DISK_B64);
        const bytes = new Uint8Array(bin.length);
        for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
        const FS = api.M.FS;
        try { FS.mkdirTree('basics-OS'); } catch (_) {}
        FS.writeFile('basics-OS/disk.img', bytes);
        api.cpu16LoadDisk(cpu.id, 'basics-OS/disk.img');
        this.app.log('loaded basics-OS/disk.img into CPU16 (' + bytes.length + ' bytes)', 'ok');
        this.app.powerOn();
      } catch (e) { this.app.log('disk load failed: ' + e.message, 'err'); }
    }

    hexRow(words, base) {
      return base.toString(16).padStart(4, '0') + ':  ' +
        words.map(w => w.toString(16).toUpperCase().padStart(4, '0')).join(' ');
    }

    refresh() {
      if (!this.view) return;
      const cpu = this.activeCpu(), api = this.app.api;
      if (!cpu) {
        this.status.textContent = 'Add a CPU16 component to inspect RAM, disk, or boot trace.';
        this.view.textContent = '';
        return;
      }
      if (this.mode === 'trace') {
        const trace = this.app.bootTrace || [];
        const last = trace[trace.length - 1];
        this.status.textContent = last
          ? `simulated cycles: ${last.cycles}  instructions: ${last.instr}  ` +
            `wall-clock boot: ${this.app.bootWallMs} ms (reported separately)`
          : 'No boot recorded — press ⏻ on the screen bezel to boot the OS.';
        const rows = trace.slice(-40).map(t =>
          `instr=${String(t.instr).padStart(3)}  PC=0x${t.pc.toString(16).padStart(4, '0')}  cycles=${t.cycles}`);
        this.view.textContent = rows.join('\n') || '(empty)';
        return;
      }
      this.status.textContent = this.mode === 'ram'
        ? 'CPU16 RAM (256 x 16-bit words) — live memory'
        : `CPU16 disk.img block ${this.block} (128 words)`;
      const pre = document.createElement('pre');
      pre.className = 'hex-dump';
      const lines = [];
      const total = this.mode === 'ram' ? 256 : 128;
      const base = this.mode === 'ram' ? 0 : this.block * 128;
      for (let i = 0; i < total; i += 8) {
        const words = [];
        for (let j = 0; j < 8; j++) {
          try {
            words.push(this.mode === 'ram'
              ? api.cpu16ReadMem(cpu.id, base + i + j)
              : api.cpu16DiskWord(cpu.id, base + i + j));
          } catch (_) { words.push(0); }
        }
        lines.push(this.hexRow(words, base + i));
      }
      pre.textContent = lines.join('\n');
      this.view.innerHTML = '';
      this.view.appendChild(pre);
    }
  }

  global.MemoryView = MemoryView;
})(window);
