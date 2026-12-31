/* Browser OHL> terminal REPL — commands map directly onto the C/WASM API. */
(function (global) {
  'use strict';
  const { KIND, SIG } = global.Ohl;
  const { sigChar, partInfo } = global.Model;

  const KIND_ALIAS = {
    nand: KIND.NAND, not: KIND.NOT, and: KIND.AND, or: KIND.OR,
    xor: KIND.XOR, nor: KIND.NOR, buf: KIND.BUF, input: KIND.BUF,
    dff: KIND.DFF, reg8: KIND.REG8,
    ram16: KIND.RAM16, disk16: KIND.DISK16, bus16: KIND.BUS16, dec16: KIND.DEC16,
    screen: KIND.SCREEN, display: KIND.SCREEN,
    ha: KIND.HALF_ADDER, 'half-adder': KIND.HALF_ADDER,
    fa: KIND.FULL_ADDER, 'full-adder': KIND.FULL_ADDER,
    adder8: KIND.ADDER8_C, adder16: KIND.ADDER16, alu16: KIND.ALU16,
    reg16: KIND.REG16, pc16: KIND.PC16, ir16: KIND.IR16, regfile: KIND.REGFILE4X16,
    cpu16: KIND.CPU16, cpu: KIND.CPU16,
    lut4: KIND.LUT4, fdce: KIND.FDCE, ff: KIND.FDCE,
    bram: KIND.BRAM, bram16: KIND.BRAM, fpga: KIND.FPGA,
    tsu: KIND.TSU, npu4: KIND.NPU, gpu4: KIND.GPU, fabric: KIND.FABRIC,
    qpu: KIND.QPU
  };
  const SIG_ALIAS = { '0': SIG['0'], '1': SIG['1'], x: SIG.X, z: SIG.Z };

  const HELP = [
    'Commands:',
    '  help                      show this list',
    '  new [name]                create an empty circuit',
    '  add <kind> [name]         nand not and or xor nor buf dff reg8 lut4 fdce bram',
    '  lut4 <id> <table>         set LUT4 16-bit truth table (decimal or 0x hex)',
    '  bram write|read <id> <addr> [value]',
    '  fpga lut <hex> | write <addr> <word> | load <word> | exec <addr> | read <addr> | clear',
    '  tsu [id] preset | seed <n> | run <sweeps> <beta0_q4> <beta1_q4> | state | energy | clear',
    '  fabric [id] adder | counter | reset   program reusable 8-LUT4+8-FDCE fabric',
    '  connect <src> <sp> <dst> <dp>',
    '  remove <id>               delete a component',
    '  rmdel <index>             delete a wire by index (see wires)',
    '  set <id> <0|1|x|z>        drive a BUF primary input',
    '  step [n] | settle | reset | schedule',
    '  inspect [id] | signals | wires | tree <id>  (compound child count)',
    '  open <id> | up | root              drill into compound subcircuit / navigate back',
    '  pin <id> [port]           pin a signal to the waveform view',
    '  demo [list|<id>]          load a built-in circuit diagram (adder = adder8_nand)',
    '  save | load | export      backend layout / download JSON',
    '  cpu console [id]          print CPU console transcript',
    '  cpu step <id> [n]          step n CPU instructions',
    '  cpu load <id> <path>       load disk.img into CPU (WASM FS)',
    '  cpu bootdisk <id>          boot embedded basics-OS disk image',
    '  cpu feed <id> <text>       append typed input to OS shell',
    '  screen <id> | screen clear <id> | screen attach <id> <cpu>',
    '  gpu: boot screen, power ONE XPU bezel (NPU4 or GPU4), type matmul or gpumatmul at os>',
    '  tiny: boot screen and type tiny at os> for SRAM/DMA/ReGLU + tiny-transformer layers on SCREEN16',
    '  benchmark <a> <b>         (available once M4/M5 are built)',
    '  clear                     clear terminal output'
  ].join('\n');

  class Terminal {
    constructor(app) {
      this.app = app;
      this.out = document.getElementById('term-output');
      this.form = document.getElementById('term-form');
      this.input = document.getElementById('term-input');
      this.history = [];
      this.hpos = 0;
      this.form.onsubmit = e => {
        e.preventDefault();
        const line = this.input.value.trim();
        if (!line) return;
        this.history.push(line); this.hpos = this.history.length;
        this.log('OHL> ' + line, 'cmd');
        try { this.run(line); } catch (err) { this.log('error: ' + err.message, 'err'); }
        this.input.value = '';
      };
      this.input.addEventListener('keydown', e => {
        if (e.key === 'ArrowUp' && this.hpos > 0) {
          e.preventDefault(); this.input.value = this.history[--this.hpos];
        } else if (e.key === 'ArrowDown' && this.hpos < this.history.length) {
          e.preventDefault();
          this.input.value = this.history[++this.hpos] || '';
        }
      });
      this.log('OHL simulator ready. Type "help" for commands.', 'ok');
    }

    log(text, cls = '') {
      const line = document.createElement('div');
      if (cls) line.className = cls;
      line.textContent = text;
      this.out.appendChild(line);
      this.out.scrollTop = this.out.scrollHeight;
    }

    run(line) {
      const a = line.split(/\s+/);
      const cmd = a[0].toLowerCase();
      const api = this.app.api, model = this.app.model, cid = model.cid;
      const num = (s, label) => {
        const n = Number(s);
        if (!Number.isInteger(n)) throw new Error('expected integer for ' + label);
        return n;
      };

      switch (cmd) {
      case 'help': this.log(HELP); break;
      case 'clear': this.out.innerHTML = ''; break;
      case 'new':
        this.app.replaceCircuit(api.createCircuit(), a[1] || 'untitled');
        this.log('created new circuit');
        break;
      case 'add': {
        const kind = KIND_ALIAS[(a[1] || '').toLowerCase()];
        if (kind === undefined) throw new Error('unknown component kind: ' + (a[1] || ''));
        const id = api.add(cid, kind, a[2] || '');
        this.app.placeAtFreeSpot(id);
        this.app.onChange();
        this.log('added #' + id + ' ' + (a[2] || partInfo(kind).label));
        break;
      }
      case 'connect':
        api.connect(cid, num(a[1], 'src'), num(a[2], 'sp'),
                    num(a[3], 'dst'), num(a[4], 'dp'));
        this.app.onChange();
        this.log('connected ' + a[1] + '.' + a[2] + ' -> ' + a[3] + '.' + a[4]);
        break;
      case 'remove':
        api.removeComponent(num(a[1], 'id'));
        this.app.onChange();
        this.log('removed component ' + a[1]);
        break;
      case 'rmwire':
        api.removeWire(cid, num(a[1], 'index'));
        this.app.onChange();
        this.log('removed wire ' + a[1]);
        break;
      case 'set': {
        const id = num(a[1], 'id');
        let port = 0, sigArg = a[2];
        if (a[3] !== undefined) { port = num(a[2], 'port'); sigArg = a[3]; }
        const sig = SIG_ALIAS[(sigArg || '').toLowerCase()];
        if (sig === undefined) throw new Error('expected signal 0, 1, x or z');
        api.setInput(id, sig);
        this.app.onChange();
        this.log('#' + id + ' input = ' + sigChar(sig));
        break;
      }
      case 'lut4': {
        const id = num(a[1], 'id');
        const table = Number(a[2]);
        if (!Number.isInteger(table) || table < 0 || table > 0xFFFF)
          throw new Error('usage: lut4 <id> <0..65535|0x0000..0xFFFF>');
        api.lut4SetTable(id, table);
        this.app.onChange();
        this.log('LUT4 #' + id + ' table = 0x' + table.toString(16).padStart(4, '0'));
        break;
      }
      case 'bram': {
        const sub = (a[1] || '').toLowerCase();
        const id = num(a[2], 'id');
        if (sub === 'write') {
          const addr = num(a[3], 'addr'), value = num(a[4], 'value');
          api.bramWrite(id, addr, value);
          this.log('BRAM #' + id + '[' + addr + '] = ' + value);
        } else if (sub === 'read') {
          const addr = num(a[3], 'addr');
          this.log('BRAM #' + id + '[' + addr + '] = ' + api.bramRead(id, addr));
        } else {
          throw new Error('usage: bram write <id> <addr> <value> | bram read <id> <addr>');
        }
        break;
      }
      case 'fpga': {
        const subs = ['lut', 'write', 'load', 'exec', 'read', 'clear'];
        let idx = 1, id = null;
        if (a[1] !== undefined && !subs.includes(String(a[1]).toLowerCase())) {
          id = num(a[1], 'fpga id'); idx = 2;
        }
        if (id == null) {
          const c = model.components().find(x => x.kind === KIND.FPGA);
          if (!c) throw new Error('no FPGA block in circuit');
          id = c.id;
        }
        const sub = String(a[idx] || '').toLowerCase();
        if (sub === 'lut') {
          const table = Number(a[idx + 1]);
          if (!Number.isInteger(table) || table < 0 || table > 0xFFFF)
            throw new Error('usage: fpga [id] lut <0..0xFFFF>');
          api.fpgaLoadW(id, table);
          this.log('FPGA #' + id + ' LUT table = 0x' + table.toString(16).padStart(4, '0'));
        } else if (sub === 'write') {
          const addr = num(a[idx + 1], 'addr'), word = num(a[idx + 2], 'word');
          api.fpgaWrite(id, addr, word);
          this.log('FPGA #' + id + ' BRAM[' + addr + '] = 0x' + (word & 0xFFFF).toString(16));
        } else if (sub === 'load') {
          const word = num(a[idx + 1], 'word');
          const ptr = api.fpgaWrPtr(id);
          api.fpgaLoadA(id, word);
          this.log('FPGA #' + id + ' load_a @ ' + ptr + ' = 0x' + (word & 0xFFFF).toString(16));
        } else if (sub === 'exec') {
          const addr = num(a[idx + 1], 'addr') || 0;
          const result = api.fpgaExec(id, addr);
          this.log('FPGA #' + id + ' exec @ ' + addr + ' -> result ' + result);
        } else if (sub === 'read') {
          const addr = num(a[idx + 1], 'addr') || 0;
          const word = api.fpgaRead(id, addr);
          this.log('FPGA #' + id + ' BRAM[' + addr + '] = 0x' + (word & 0xFFFF).toString(16));
        } else if (sub === 'clear') {
          api.fpgaClear(id);
          this.log('FPGA #' + id + ' cleared');
        } else {
          throw new Error('usage: fpga [id] lut|write|load|exec|read|clear ...');
        }
        this.app.onChange();
        break;
      }
      case 'tsu': {
        const subs = ['preset', 'seed', 'run', 'state', 'energy', 'clear', 'loadw', 'loada'];
        let idx = 1, id = null;
        if (a[1] !== undefined && !subs.includes(String(a[1]).toLowerCase())) {
          id = num(a[1], 'tsu id'); idx = 2;
        }
        if (id == null) {
          const c = model.components().find(x => x.kind === KIND.TSU);
          if (!c) throw new Error('no TSU block in circuit');
          id = c.id;
        }
        const sub = String(a[idx] || '').toLowerCase();
        if (sub === 'preset') {
          api.tsuClear(id);
          for (let i = 0; i < 16; i++) api.tsuLoadW(id, 0x1111);
          api.tsuLoadA(id, 0); api.tsuLoadA(id, 0);
          this.log('TSU #' + id + ' J=+1 all-to-all preset loaded');
        } else if (sub === 'seed') {
          const seed = num(a[idx + 1], 'seed') >>> 0;
          api.tsuSetSeed(id, seed);
          this.log('TSU #' + id + ' seed = ' + seed);
        } else if (sub === 'loadw') {
          const word = num(a[idx + 1], 'word') & 0xFFFF;
          api.tsuLoadW(id, word);
          this.log('TSU #' + id + ' load_w 0x' + word.toString(16).padStart(4, '0'));
        } else if (sub === 'loada') {
          const word = num(a[idx + 1], 'word') & 0xFFFF;
          api.tsuLoadA(id, word);
          this.log('TSU #' + id + ' load_a 0x' + word.toString(16).padStart(4, '0'));
        } else if (sub === 'run') {
          const sweeps = a[idx + 1] === undefined ? 8 : num(a[idx + 1], 'sweeps');
          const b0 = a[idx + 2] === undefined ? 4 : num(a[idx + 2], 'beta0');
          const b1 = a[idx + 3] === undefined ? 64 : num(a[idx + 3], 'beta1');
          const state = api.tsuRun(id, sweeps, b0, b1);
          this.log('TSU #' + id + ' state=0x' + state.toString(16).padStart(2, '0') +
                   ' energy=' + api.tsuEnergy(id) + ' cycles=' + api.tsuCycles(id));
        } else if (sub === 'state') {
          this.log('TSU #' + id + ' state=0x' + api.tsuState(id).toString(16).padStart(2, '0'));
        } else if (sub === 'energy') {
          this.log('TSU #' + id + ' energy=' + api.tsuEnergy(id));
        } else if (sub === 'clear') {
          api.tsuClear(id);
          this.log('TSU #' + id + ' cleared');
        } else {
          throw new Error('usage: tsu [id] preset|seed|loadw|loada|run|state|energy|clear ...');
        }
        this.app.onChange();
        break;
      }
      case 'fabric': {
        const subs = ['adder', 'counter', 'reset'];
        let idx = 1, id = null;
        if (a[1] !== undefined && !subs.includes(String(a[1]).toLowerCase())) {
          id = num(a[1], 'fabric id'); idx = 2;
        }
        if (id == null) {
          const c = model.components().find(x => x.kind === KIND.FABRIC);
          if (!c) throw new Error('no FABRIC block in circuit');
          id = c.id;
        }
        const sub = String(a[idx] || '').toLowerCase();
        if (sub === 'reset') {
          api.fabricReset(id);
          this.log('FABRIC #' + id + ' reset to passthrough');
        } else if (sub === 'adder') {
          api.fabricReset(id);
          api.fabricSetLut(id, 0, 0x6996); api.fabricSetLut(id, 1, 0x00E8);
          for (let t = 0; t < 2; t++) {
            for (let k = 0; k < 3; k++) api.fabricSetLutIn(id, t, k, k);
            api.fabricSetLutIn(id, t, 3, 24);
          }
          for (let o = 0; o < 8; o++) api.fabricSetOut(id, o, 24);
          api.fabricSetOut(id, 0, 8); api.fabricSetOut(id, 1, 9);
          this.log('FABRIC #' + id + ' programmed as full adder');
        } else if (sub === 'counter') {
          api.fabricReset(id);
          api.fabricSetLut(id, 0, 0x5555); api.fabricSetLut(id, 1, 0x5555);
          api.fabricSetLutIn(id, 0, 0, 16); api.fabricSetLutIn(id, 1, 0, 17);
          api.fabricSetFfD(id, 0, 8); api.fabricSetFfD(id, 1, 9);
          api.fabricSetFfCe(id, 0, 25); api.fabricSetFfCe(id, 1, 16);
          api.fabricSetFfClr(id, 0, 0); api.fabricSetFfClr(id, 1, 0);
          for (let o = 0; o < 8; o++) api.fabricSetOut(id, o, 24);
          api.fabricSetOut(id, 0, 16); api.fabricSetOut(id, 1, 17);
          api.fabricForceFf(id, 0, 1); api.fabricForceFf(id, 1, 1);
          this.log('FABRIC #' + id + ' programmed as 2-bit counter');
        } else {
          throw new Error('usage: fabric [id] adder|counter|reset');
        }
        this.app.onChange();
        break;
      }
      case 'step':
        this.app.doStep(a[1] === undefined ? 1 : num(a[1], 'cycles'));
        this.log('cycles = ' + api.cycles(this.app.root.cid));
        break;
      case 'settle': api.settle(this.app.root.cid); this.app.onChange(); this.log('settled'); break;
      case 'reset': api.reset(this.app.root.cid); this.app.onChange(); this.log('reset'); break;
      case 'schedule': api.schedule(this.app.root.cid); this.log('schedule OK'); break;
      case 'inspect': {
        const snap = this.app.snapshot;
        if (a[1] !== undefined) {
          const id = num(a[1], 'id');
          const st = snap.states.get(id);
          if (!st) throw new Error('no component #' + id);
          this.log(`#${id} ${api.name(id)} (${partInfo(api.kind(id)).label}) in=[${st.in.map(sigChar)}] out=[${st.out.map(sigChar)}]`);
        } else {
          this.log(`circuit "${model.name}": ${api.count(cid)} components, ${api.wireCount(cid)} wires, ${api.cycles(cid)} cycles`);
          for (const c of model.components()) {
            const st = snap.states.get(c.id);
            this.log(`  #${c.id} ${c.name.padEnd(18)} ${partInfo(c.kind).label.padEnd(5)} in=[${st.in.map(sigChar)}] out=[${st.out.map(sigChar)}]`);
          }
        }
        break;
      }
      case 'tree': {
        const id = num(a[1], 'id');
        this.log('#' + id + ' ' + api.name(id) + ' (' + partInfo(api.kind(id)).label +
                 ') contains ' + api.compoundCount(id) + ' components (recursive)');
        break;
      }
      case 'open': {
        const key = a[1];
        if (!key) throw new Error('usage: open <id|name>');
        const target = Number.isInteger(Number(key))
          ? Number(key)
          : (model.components().find(c => c.name === key) || {}).id;
        if (!target || !this.app.openComponent(target))
          throw new Error('no drillable compound named ' + key);
        break;
      }
      case 'up':
        this.app.up();
        break;
      case 'root':
        this.app.navigate([]);
        break;
      case 'signals': {
        const snap = this.app.snapshot;
        for (const c of model.components())
          this.log(`#${c.id} ${c.name}: out=[${snap.states.get(c.id).out.map(sigChar)}]`);
        break;
      }
      case 'wires': {
        const byId = new Map(model.components().map(c => [c.id, c]));
        for (const w of model.wires()) {
          const s = byId.get(w.src), d = byId.get(w.dst);
          this.log(`  [${w.index}] ${s ? s.name : '?'}[${w.sp}] -> ${d ? d.name : '?'}[${w.dp}]`);
        }
        break;
      }
      case 'pin':
        this.app.dashboard.addTrace(num(a[1], 'id'), a[2] === undefined ? 0 : num(a[2], 'port'));
        this.log('pinned signal to waveform');
        break;
      case 'demo': {
        const list = this.app.api.demoList();
        if (!a[1] || a[1].toLowerCase() === 'list') {
          this.log('Built-in circuits:\n' + list.map((d, i) =>
            `  ${String(i + 1).padStart(2)}. ${d.id.padEnd(18)}${d.label}`).join('\n'));
          break;
        }
        let id = a[1].toLowerCase();
        if (/^\d+$/.test(id)) {
          const idx = Number(id) - 1;
          if (idx < 0 || idx >= list.length)
            throw new Error('unknown circuit number: ' + a[1] + ' (try "demo list")');
          id = list[idx].id;
        }
        if (id === 'adder') id = 'adder8_nand';
        if (!list.some(d => d.id === id)) throw new Error('unknown circuit: ' + a[1] + ' (try "demo list")');
        this.app.loadDemo(id);
        break;
      }
      case 'save':
        this.app.saveLayout();
        break;
      case 'load':
        this.app.loadSavedLayout();
        break;
      case 'export':
        this.app.downloadJSON();
        this.log('downloaded JSON');
        break;
      case 'cpu': {
        const sub = (a[1] || '').toLowerCase();
        const cpus = model.components().filter(c => c.kind === KIND.CPU16);
        const target = a[2] !== undefined && Number.isInteger(Number(a[2]))
          ? Number(a[2]) : (cpus[0] ? cpus[0].id : null);
        if (sub === 'console') {
          if (!target) throw new Error('no CPU16 in circuit');
          this.log('CPU console:\n' + api.cpu16Console(target));
          this.log('PC=' + api.cpu16Pc(target).toString(16) +
                   ' halted=' + api.cpu16Halted(target) +
                   ' instructions=' + api.cpu16Instructions(target) +
                   ' cycles=' + api.cpu16Cycles(target), 'ok');
        } else if (sub === 'step') {
          if (!target) throw new Error('no CPU16 in circuit');
          api.cpu16Step(target, a[3] === undefined ? 1 : num(a[3], 'count'));
          this.app.onChange();
          this.log('stepped CPU; PC=' + api.cpu16Pc(target).toString(16));
        } else if (sub === 'load') {
          if (!target || !a[3]) throw new Error('usage: cpu load <id> <path>');
          api.cpu16LoadDisk(target, a[3]);
          this.log('loaded disk into CPU', 'ok');
        } else if (sub === 'bootdisk') {
          if (!target) throw new Error('no CPU16 in circuit');
          api.cpu16BootEmbedded(target);
          this.app.onChange();
          this.log('booted embedded basics-OS disk image', 'ok');
        } else if (sub === 'feed') {
          if (!target || a[3] === undefined) throw new Error('usage: cpu feed <id> <text>');
          api.cpu16FeedStdin(target, a.slice(3).join(' ') + '\n');
          this.app.refresh();
          this.log('fed input to OS shell', 'ok');
        } else this.log('usage: cpu console|step|load|bootdisk|feed', 'err');
        break;
      }
      case 'screen': {
        const screens = model.components().filter(c => c.kind === KIND.SCREEN);
        const target = (a[1] && a[1] !== 'clear' && a[1] !== 'attach')
          ? num(a[1], 'screen id')
          : (screens[0] ? screens[0].id : null);
        const sub = (a[1] === 'clear' || a[1] === 'attach') ? a[1]
          : (a[2] === 'clear' ? 'clear' : 'text');
        if (sub === 'clear') {
          if (!target) throw new Error('no SCREEN16 in circuit');
          api.screenClear(target);
          this.app.refresh();
          this.log('screen cleared');
        } else if (sub === 'attach') {
          api.screenAttach(num(a[2], 'screen id'), num(a[3], 'cpu id'));
          this.app.refresh();
          this.log('screen attached to CPU', 'ok');
        } else {
          if (!target) throw new Error('no SCREEN16 in circuit');
          this.log('SCREEN16:\n' + api.screenText(target));
        }
        break;
      }
      case 'benchmark':
        this.log('benchmark ' + (a[1] || '?') + ' vs ' + (a[2] || '?') +
                 ' will be available after M4 (GPU) and M5 (NPU).', 'ok');
        break;
      default:
        throw new Error('unknown command: ' + cmd + ' (try "help")');
      }
    }
  }

  global.Terminal = Terminal;
})(window);
