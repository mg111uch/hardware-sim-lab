/* OHL browser app bootstrap: WASM init, toolbar, palette, tabs and main loop. */
(function (global) {
  'use strict';
  const { Ohl, Model, Editor, Dashboard, Terminal, OhlNetlist, FpgaPanel, TsuPanel, FabricPanel, QpuPanel } = global;
  const { KIND, SIG } = Ohl;
  const { PARTS } = Model;

  const app = {
    api: null, root: null, model: null, hierarchy: [], snapshot: null,
    selected: null, tool: 'select', demoId: null, kbdBuffer: '',
    bootTrace: [], bootWallMs: 0, bootStartMs: 0,
    xpuPower: { npu: true, gpu: false, fpga: false, tsu: false, qpu: false }, /* all 5 XPUs mutually exclusive */
    editor: null, dashboard: null, terminal: null, memoryView: null, running: false, timer: null
  };
  global.ohlApp = app;

  function setStatus(text, cls = '') {
    const el = document.getElementById('status');
    el.textContent = text; el.className = 'status ' + cls;
  }
  app.log = (msg, cls) => { if (app.terminal) app.terminal.log(msg, cls); else console.log(msg); };

  app.refresh = function () {
    if (!app.api || !app.model) return;
    app.snapshot = app.api.snapshot(app.model.cid);
    if (app.dashboard) app.dashboard.refresh(app.snapshot);
    if (app.editor) app.editor.redraw();
    app.renderKeyboard();
    if (app.memoryView) app.memoryView.refresh();
    if (app.fpgaPanel) app.fpgaPanel.refresh();
    if (app.tsuPanel) app.tsuPanel.refresh();
    if (app.fabricPanel) app.fabricPanel.refresh();
    if (app.qpuPanel) app.qpuPanel.refresh();
  };

  /* Soft keyboard attached to the on-canvas SCREEN16 + CPU16 */
  app.activeScreen = function () {
    if (!app.model || app.inView()) return null;
    return app.model.components().find(c => c.kind === KIND.SCREEN) || null;
  };
  app.activeCpu = function () {
    if (!app.model || app.inView()) return null;
    return app.model.components().find(c => c.kind === KIND.CPU16) || null;
  };
  app.keyboardActive = function () {
    return !!(app.api && app.activeScreen());
  };
  const XPU_KEYS = ['npu', 'gpu', 'fpga', 'tsu', 'qpu'];
  app.syncXpuMask = function () {
    const cpu = app.activeCpu();
    if (!cpu || !app.api) return;
    let mask = 0;
    if (app.powered) {
      const active = XPU_KEYS.findIndex(k => app.xpuPower[k]);
      if (active >= 0) mask = 1 << active;
    }
    app.api.cpu16SetXpuMask(cpu.id, mask);
  };
  app.toggleXpuPower = function (kind) {
    const key = kind === KIND.GPU ? 'gpu' : kind === KIND.FPGA ? 'fpga'
              : kind === KIND.TSU ? 'tsu' : kind === KIND.QPU ? 'qpu' : 'npu';
    const label = k => (k === 'gpu' ? 'GPU4' : k === 'fpga' ? 'FPGA'
                        : k === 'tsu' ? 'TSU' : k === 'qpu' ? 'QPU' : 'NPU4');
    if (!app.powered) { app.log('Power on the screen first', 'err'); return; }
    if (app.xpuPower[key]) {
      app.xpuPower[key] = false;
      app.syncXpuMask();
      app.log(label(key) + ' powered off', 'ok');
    } else {
      const wasOn = XPU_KEYS.filter(k => k !== key && app.xpuPower[k]);
      for (const k of XPU_KEYS) app.xpuPower[k] = (k === key);
      app.syncXpuMask();
      app.log(label(key) + ' powered on' +
              (wasOn.length ? ' (' + wasOn.map(label).join(', ') +
               ' powered off)' : ''), 'ok');
    }
    app.refresh();
  };
  app.powerOff = function () {
    if (app.bootTimer) { clearTimeout(app.bootTimer); app.bootTimer = null; }
    if (app.shutdownTimer) { clearTimeout(app.shutdownTimer); app.shutdownTimer = null; }
    app.booting = false;
    app.shuttingDown = false;
    app.powered = false;
    app.kbdBuffer = '';
    const scr = app.activeScreen();
    if (scr) app.api.screenClear(scr.id);
    app.syncXpuMask();
    app.log('power off', 'ok');
    app.refresh();
  };
  app.togglePower = function () {
    if (app.powered || app.booting) app.powerOff();
    else app.powerOn();
  };
  app.powerOn = function () {
    const scr = app.activeScreen(), cpu = app.activeCpu();
    if (!scr || !cpu) return;
    if (app.bootTimer) { clearTimeout(app.bootTimer); app.bootTimer = null; }
    app.booting = true;
    app.powered = true;
    app.kbdBuffer = '';
    app.bootTrace = [];
    app.bootStartMs = Date.now();
    app.syncXpuMask();
    app.api.screenClear(scr.id);
    app.api.cpu16PowerOn(cpu.id);
    app.api.screenAttach(scr.id, cpu.id); /* reset screen cursor for fresh boot */
    app.refresh();
    app.log('power on: booting basics-OS…', 'ok');
    let steps = 0;
    const tick = () => {
      if (!app.booting || !app.activeCpu() || app.activeCpu().id !== cpu.id) {
        app.bootTimer = null; return;
      }
      if (steps++ < 200 && !app.api.cpu16Halted(cpu.id)) {
        app.api.cpu16Step(cpu.id, 1);
        app.bootTrace.push({
          instr: app.api.cpu16Instructions(cpu.id),
          pc: app.api.cpu16Pc(cpu.id),
          cycles: app.api.cpu16Cycles(cpu.id)
        });
        if (app.bootTrace.length > 200) app.bootTrace.shift();
        app.refresh();
        app.bootTimer = setTimeout(tick, 25);
      } else {
        app.booting = false;
        app.bootTimer = null;
        app.bootWallMs = Date.now() - app.bootStartMs;
        app.refresh();
        app.log('OS booted — type HELP, LS, RUN PROG or EXIT', 'ok');
      }
    };
    tick();
  };
  app.runUntilHalt = function () {
    const cpu = app.activeCpu();
    if (!cpu) return;
    let guard = 0;
    while (guard++ < 2000 && !app.api.cpu16Halted(cpu.id))
      app.api.cpu16Step(cpu.id, 1);
    app.refresh();
  };
  app.sendKey = function (key) {
    if (!app.keyboardActive() || !app.powered || app.booting || app.shuttingDown) return;
    const scr = app.activeScreen(), cpu = app.activeCpu();
    if (key === 'ENTER') {
      const line = app.kbdBuffer + '\n';
      app.kbdBuffer = '';
      if (scr) app.api.screenEcho(scr.id, '\n');
      if (cpu) {
        app.api.cpu16FeedStdin(cpu.id, line);
        app.runUntilHalt();
      }
      app.refresh();
      if (/^\s*EXIT\s*$/i.test(line) && cpu && app.api.cpu16Halted(cpu.id)) {
        /* Show "Shutting down MCS..." for a moment, then power the screen off */
        app.shuttingDown = true;
        app.refresh();
        app.shutdownTimer = setTimeout(() => {
          app.shutdownTimer = null;
          app.powerOff();
        }, 900);
      }
    } else if (key === 'BKSP') {
      if (app.kbdBuffer.length) {
        app.kbdBuffer = app.kbdBuffer.slice(0, -1);
        if (scr) app.api.screenBackspace(scr.id);
        app.refresh();
      }
    } else if (key.length === 1 && key >= ' ' && key <= '~') {
      app.kbdBuffer += key;
      if (scr) app.api.screenEcho(scr.id, key);
      app.refresh();
    }
  };
  app.renderKeyboard = function () {
    const bar = document.getElementById('soft-keyboard');
    if (!bar) return;
    const visible = app.keyboardActive();
    if (bar.hidden === visible && app.editor) app.editor.resize();
    bar.hidden = !visible;
    bar.querySelectorAll('.kbd-row button').forEach(b => {
      b.disabled = !app.powered || !!app.booting || !!app.shuttingDown;
    });
  };

  function buildKeyboard() {
    const bar = document.getElementById('soft-keyboard');
    const line = document.createElement('div');
    line.className = 'kbd-line';
    const tip = document.createElement('span'); tip.className = 'kbd-tip';
    tip.textContent = 'click ⏻ on the screen bezel to power on, then type commands here';
    line.appendChild(tip);
    bar.appendChild(line);
    const rows = [
      ['q','w','e','r','t','y','u','i','o','p'],
      ['a','s','d','f','g','h','j','k','l','BKSP'],
      ['z','x','c','v','b','n','m','0','1','2',' ','ENTER']
    ];
    const pushRow = keys => {
      const row = document.createElement('div'); row.className = 'kbd-row';
      for (const k of keys) {
        const b = document.createElement('button');
        b.textContent = k === ' ' ? 'SPC' : (k === 'BKSP' ? '⌫' : (k === 'ENTER' ? 'ENTER' : k));
        if (k === ' ' || k === 'BKSP' || k === 'ENTER') b.className = 'wide';
        if (k === 'ENTER') b.classList.add('enter');
        b.onclick = () => app.sendKey(k);
        row.appendChild(b);
      }
      bar.appendChild(row);
    };
    rows.forEach(pushRow);
    window.addEventListener('keydown', e => {
      if (!app.keyboardActive()) return;
      if (e.ctrlKey || e.metaKey || e.altKey) return;
      if (['INPUT', 'TEXTAREA', 'SELECT'].includes(document.activeElement.tagName)) return;
      if (e.key === 'Enter') { e.preventDefault(); app.sendKey('ENTER'); }
      else if (e.key === 'Backspace') { e.preventDefault(); app.sendKey('BKSP'); }
      else if (e.key.length === 1 && e.key >= ' ' && e.key <= '~') {
        e.preventDefault(); app.sendKey(e.key);
      }
    });
  }
  app.inView = function () { return app.hierarchy.length > 0; };
  app.onChange = function () {
    const rootCid = app.root ? app.root.cid : app.model.cid;
    try { app.api.settle(rootCid); } catch (e) { app.log('error: ' + e.message, 'err'); }
    app.refresh();
  };
  app.onSelect = function (id) { app.selected = id; app.refresh(); };
  app.setTool = function (tool) {
    app.tool = tool;
    document.querySelectorAll('.tool').forEach(b =>
      b.classList.toggle('active', b.dataset.tool === String(tool)));
    document.querySelectorAll('.part').forEach(b =>
      b.classList.toggle('active', Number(b.dataset.kind) === tool));
  };
  app.doStep = function (n = 1) {
    app.api.step(app.root ? app.root.cid : app.model.cid, n);
    app.snapshot = app.api.snapshot(app.model.cid);
    if (app.dashboard) app.dashboard.record(app.snapshot);
    app.refresh();
  };

  app.showModel = function (model) {
    if (app.bootTimer) { clearTimeout(app.bootTimer); app.bootTimer = null; }
    if (app.shutdownTimer) { clearTimeout(app.shutdownTimer); app.shutdownTimer = null; }
    app.booting = false;
    app.shuttingDown = false;
    app.powered = false;
    app.kbdBuffer = '';
    app.model = model;
    app.selected = null;
    if (app.dashboard) app.dashboard.clearTraces();
    if (app.editor) app.editor.setRoutes(model && model.routes ? model.routes : new Map());
    app.refresh();
    if (app.editor) app.editor.fitView();
    app.renderHierarchy();
  };

  /* Drill down through compound/CPU16 subcircuits by component name. */
  app.navigate = function (path) {
    app.api.closeViews();
    let cur = app.root.model;
    const stack = [];
    for (const name of path) {
      const c = cur.components().find(x => x.name === name);
      if (!c || !app.api.hasSubcircuit(c.id)) break;
      const vid = app.api.openView(c.id);
      const vm = new Model.Model(app.api, vid, name + ' · internal');
      vm.autoLayout();
      stack.push({ name, cid: vid, model: vm });
      cur = vm;
    }
    app.hierarchy = stack;
    app.showModel(cur);
    app.log(stack.length
      ? 'viewing ' + app.root.name + ' › ' + stack.map(s => s.name).join(' › ') + ' (read-only)'
      : 'returned to ' + app.root.name, 'ok');
  };
  app.openComponent = function (id) {
    if (!app.api.hasSubcircuit(id)) return false;
    app.navigate([...app.hierarchy.map(e => e.name), app.api.name(id)]);
    return true;
  };
  app.up = function () {
    if (app.hierarchy.length) app.navigate(app.hierarchy.slice(0, -1).map(e => e.name));
  };
  app.renderHierarchy = function () {
    const bar = document.getElementById('hierarchy');
    if (!bar) return;
    bar.innerHTML = '';
    const rootBtn = document.createElement('button');
    rootBtn.className = 'crumb';
    rootBtn.textContent = '▤ ' + (app.root ? app.root.name : app.model.name);
    rootBtn.onclick = () => app.navigate([]);
    bar.appendChild(rootBtn);
    app.hierarchy.forEach((entry, idx) => {
      const sep = document.createElement('span'); sep.className = 'sep'; sep.textContent = '›';
      const btn = document.createElement('button');
      btn.className = 'crumb'; btn.textContent = entry.name;
      btn.onclick = () => app.navigate(app.hierarchy.slice(0, idx + 1).map(e => e.name));
      bar.append(sep, btn);
    });
    if (app.inView()) {
      const badge = document.createElement('span');
      badge.className = 'badge'; badge.textContent = '[read-only view]';
      const up = document.createElement('button');
      up.textContent = '↑ Up'; up.onclick = () => app.up();
      bar.append(badge, up);
    } else {
      const tip = document.createElement('span');
      tip.className = 'tip';
      tip.textContent = 'double-click a compound block to inspect its gates';
      bar.appendChild(tip);
    }
    if (app.editor) app.editor.resize();
  };

  app.replaceCircuit = function (cid, name, model) {
    const old = app.root ? app.root.cid : (app.model ? app.model.cid : null);
    if (old) { try { app.api.destroyCircuit(old); } catch (_) {} }
    app.api.closeViews();
    app.hierarchy = [];
    const m = model || new Model.Model(app.api, cid, name);
    app.root = { cid: m.cid, name: m.name, model: m };
    app.demoId = null;
    app.showModel(m);
    app.setDropdown(null);
  };
  app.placeAtFreeSpot = function (id) {
    const used = new Set(app.model.components().map(c => `${c.pos.x},${c.pos.y}`));
    let x = 60, y = 60;
    while (used.has(`${x},${y}`)) { x += 100; if (x > 900) { x = 60; y += 65; } }
    app.model.setPos(id, x, y);
  };
  app.downloadJSON = function () {
    const json = app.model.toJSON(app.snapshot, app.editor ? app.editor.routes : null);
    const blob = new Blob([json], { type: 'application/json' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = (app.model.name || 'circuit') + '.ohl.json';
    a.click();
    URL.revokeObjectURL(a.href);
  };
  app.setDropdown = function (demoId) {
    const sel = document.getElementById('demo-select');
    if (!sel) return;
    const prev = sel.querySelector('option[data-current="1"]');
    if (prev) prev.remove();
    if (demoId && [...sel.options].some(o => o.value === demoId)) {
      sel.value = demoId;
      return;
    }
    const cur = document.createElement('option');
    cur.value = '__current__';
    cur.dataset.current = '1';
    cur.textContent = app.model ? 'Current: ' + app.model.name : 'Load circuit…';
    sel.insertBefore(cur, sel.firstChild);
    sel.value = '__current__';
  };

  app.applyBackendLayout = async function (model, demoId) {
    try {
      const resp = await fetch('/ohl/api/layouts/' + encodeURIComponent(demoId));
      if (!resp.ok) return 0;
      const data = await resp.json();
      return data.ok ? model.applyLayout(data.positions) : 0;
    } catch (_) { return 0; }
  };
  app.saveLayout = async function (opts = {}) {
    if (!app.demoId) {
      if (!opts.silent) app.log('Select a built-in circuit first to save its layout', 'err');
      return;
    }
    const positions = {};
    for (const c of app.model.components()) positions[c.name] = { x: c.pos.x, y: c.pos.y };
    try {
      const resp = await fetch('/ohl/api/layouts/' + encodeURIComponent(app.demoId), {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ positions })
      });
      const data = await resp.json();
      if (!opts.silent) {
        app.log(data.ok ? 'Saved layout to backend (' + data.count + ' components)'
                        : 'Save failed: ' + (data.error || resp.status), data.ok ? 'ok' : 'err');
      }
    } catch (e) {
      if (!opts.silent) app.log('Save failed: ' + e.message, 'err');
    }
  };
  let layoutSaveTimer = null;
  /* Debounced auto-save whenever components are moved. */
  app.scheduleLayoutSave = function () {
    if (!app.demoId) return;
    if (layoutSaveTimer) clearTimeout(layoutSaveTimer);
    layoutSaveTimer = setTimeout(() => {
      layoutSaveTimer = null;
      app.saveLayout({ silent: true });
    }, 250);
  };
  app.loadSavedLayout = async function () {
    if (app.demoId) await app.loadDemo(app.demoId);
    else app.log('Select a built-in circuit first to load its saved layout', 'err');
  };

  app.loadDemo = async function (id) {
    const entry = app.api.demoList().find(d => d.id === id);
    const cid = app.api.createCircuit();
    const model = new Model.Model(app.api, cid, entry ? entry.label : id);
    app.api.loadDemo(cid, id);
    model.autoLayout();
    if (id === 'cpu16_xpus') {
      /* 2-column XPU layout: CPU/SCREEN top, NPU/GPU middle, FPGA/TSU bottom */
      const byName = n => model.components().find(c => c.name === n);
      const cpu = byName('cpu16'), npu = byName('npu4');
      const gpu = byName('gpu4'), scr = byName('screen');
      const fpga = byName('fpga'), tsu = byName('tsu'), qpu = byName('qpu');
      if (cpu) model.setPos(cpu.id, 60, 20);
      if (scr) model.setPos(scr.id, 440, 20);
      if (npu) model.setPos(npu.id, 60, 230);
      if (gpu) model.setPos(gpu.id, 440, 230);
      if (fpga) model.setPos(fpga.id, 60, 440);
      if (tsu) model.setPos(tsu.id, 440, 440);
      if (qpu) model.setPos(qpu.id, 60, 650);
    }
    if (id === 'fpga_fdce') {
      const byName = n => model.components().find(c => c.name === n);
      const pos = [['d', 60, 60], ['ce', 60, 130], ['clr', 60, 200],
                   ['q', 280, 130]];
      for (const [n, x, y] of pos) {
        const c = byName(n);
        if (c) model.setPos(c.id, x, y);
      }
    }
    if (id === 'fpga_fabric') {
      const byName = n => model.components().find(c => c.name === n);
      const pos = [['a', 60, 80], ['b', 60, 150], ['cin', 60, 220],
                   ['fabric', 280, 80]];
      for (const [n, x, y] of pos) {
        const c = byName(n);
        if (c) model.setPos(c.id, x, y);
      }
    }
    if (id === 'fpga_counter2') {
      const byName = n => model.components().find(c => c.name === n);
      const pos = [['zero', 60, 80], ['one', 60, 210],
                   ['not_q0', 240, 90], ['q0', 440, 80],
                   ['not_q1', 240, 250], ['q1', 440, 240]];
      for (const [n, x, y] of pos) {
        const c = byName(n);
        if (c) model.setPos(c.id, x, y);
      }
    }
    if (id === 'fpga_toggle') {
      const byName = n => model.components().find(c => c.name === n);
      const pos = [['ce', 60, 60], ['clr', 60, 170], ['zero', 60, 280],
                   ['not_q', 260, 140], ['q', 460, 140]];
      for (const [n, x, y] of pos) {
        const c = byName(n);
        if (c) model.setPos(c.id, x, y);
      }
    }
    if (id === 'fpga_lut4') {
      const byName = n => model.components().find(c => c.name === n);
      const pos = [['in0', 60, 60], ['in1', 60, 130],
                   ['in2', 60, 200], ['in3', 60, 270],
                   ['lut', 260, 140]];
      for (const [n, x, y] of pos) {
        const c = byName(n);
        if (c) model.setPos(c.id, x, y);
      }
    }
    const applied = await app.applyBackendLayout(model, id);
    app.replaceCircuit(cid, model.name, model);
    app.demoId = id;
    app.snapshot = app.api.snapshot(cid);
    if (app.dashboard) app.dashboard.record(app.snapshot);
    app.refresh();
    app.editor.fitView();
    app.setDropdown(id);
    app.log('loaded circuit: ' + model.name + ' (' + app.api.count(cid) + ' components)' +
            (applied ? ', restored ' + applied + ' saved positions' : ''), 'ok');
  };

  app.loadNetlistDemo = async function (name) {
    try {
      const text = await OhlNetlist.fetchNetlist('netlists/' + name + '.net');
      const model = OhlNetlist.parse(app.api, text, 'FPGA netlist · ' + name);
      const layoutId = 'netlist_' + name;
      const applied = await app.applyBackendLayout(model, layoutId);
      app.replaceCircuit(model.cid, model.name, model);
      app.demoId = layoutId;
      app.snapshot = app.api.snapshot(model.cid);
      if (app.dashboard) app.dashboard.record(app.snapshot);
      app.refresh();
      app.editor.fitView();
      app.setDropdown(null);
      app.log('loaded netlist: ' + name + ' (' + app.api.count(model.cid) + ' components)' +
              (applied ? ', restored ' + applied + ' saved positions' : ''), 'ok');
    } catch (e) {
      app.log('netlist load failed: ' + e.message, 'err');
    }
  };

  function buildStarter() {
    const api = app.api, cid = app.model.cid, m = app.model;
    const a = api.add(cid, KIND.BUF, 'a'); m.setPos(a, 60, 60);
    const b = api.add(cid, KIND.BUF, 'b'); m.setPos(b, 60, 180);
    const n1 = api.add(cid, KIND.NAND, 'n1'); m.setPos(n1, 200, 100);
    const n2 = api.add(cid, KIND.NAND, 'n2'); m.setPos(n2, 340, 60);
    const n3 = api.add(cid, KIND.NAND, 'n3'); m.setPos(n3, 340, 180);
    const n4 = api.add(cid, KIND.NAND, 'xor_out'); m.setPos(n4, 480, 100);
    const dff = api.add(cid, KIND.DFF, 'q'); m.setPos(dff, 620, 100);
    api.connect(cid, a, 0, n1, 0); api.connect(cid, b, 0, n1, 1);
    api.connect(cid, a, 0, n2, 0); api.connect(cid, n1, 0, n2, 1);
    api.connect(cid, b, 0, n3, 0); api.connect(cid, n1, 0, n3, 1);
    api.connect(cid, n2, 0, n4, 0); api.connect(cid, n3, 0, n4, 1);
    api.connect(cid, n4, 0, dff, 0);
    api.setInput(a, SIG['1']); api.setInput(b, SIG['0']);
    api.settle(cid);
  }

  function buildPalette() {
    const box = document.getElementById('palette-parts');
    for (const [kind, info] of Object.entries(PARTS)) {
      const btn = document.createElement('button');
      btn.className = 'part'; btn.dataset.kind = kind;
      btn.textContent = '+ ' + info.label;
      btn.onclick = () => app.setTool(Number(kind));
      box.appendChild(btn);
    }
    document.querySelectorAll('.tool').forEach(btn =>
      btn.onclick = () => app.setTool(btn.dataset.tool));
  }

  function bindTabs() {
    document.querySelectorAll('.tab').forEach(tab => {
      tab.onclick = () => {
        document.querySelectorAll('.tab').forEach(t => t.classList.remove('active'));
        document.querySelectorAll('.tab-pane').forEach(p => p.classList.remove('active'));
        tab.classList.add('active');
        document.getElementById('tab-' + tab.dataset.tab).classList.add('active');
        if (tab.dataset.tab === 'inspector' && app.dashboard) app.dashboard.drawWaveform();
        if (tab.dataset.tab === 'memory' && app.memoryView) app.memoryView.refresh();
        if (tab.dataset.tab === 'fpga' && app.fpgaPanel) app.fpgaPanel.refresh();
        if (tab.dataset.tab === 'tsu' && app.tsuPanel) app.tsuPanel.refresh();
        if (tab.dataset.tab === 'fabric' && app.fabricPanel) app.fabricPanel.refresh();
        if (tab.dataset.tab === 'qpu' && app.qpuPanel) app.qpuPanel.refresh();
      };
    });
  }

  function bindInspectorSplit() {
    const pane = document.getElementById('tab-inspector');
    const top = document.getElementById('inspector-top');
    const divider = document.getElementById('inspector-divider');
    if (!pane || !top || !divider) return;
    const KEY = 'ohl.inspectorWaveformRatio';
    const clamp = r => Math.max(0.15, Math.min(0.85, r));
    let ratio = 0.5;
    try {
      const saved = parseFloat(localStorage.getItem(KEY));
      if (Number.isFinite(saved)) ratio = clamp(saved);
    } catch (_) {}
    const apply = () => { top.style.flex = `0 0 ${(ratio * 100).toFixed(2)}%`; };
    const draw = () => { if (app.dashboard) app.dashboard.drawWaveform(); };
    apply();
    divider.addEventListener('pointerdown', e => {
      if (e.button !== undefined && e.button !== 0) return;
      e.preventDefault();
      divider.classList.add('dragging');
      const rect = pane.getBoundingClientRect();
      const move = ev => {
        if (!rect.height) return;
        const divH = divider.offsetHeight || 7;
        const minTop = 60, minWave = 90;
        const maxTop = Math.max(minTop, rect.height - minWave - divH);
        const topPx = Math.min(maxTop, Math.max(minTop, ev.clientY - rect.top));
        ratio = clamp(topPx / rect.height);
        apply();
        draw();
      };
      const up = () => {
        divider.classList.remove('dragging');
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        window.removeEventListener('pointercancel', up);
        try { localStorage.setItem(KEY, ratio.toFixed(4)); } catch (_) {}
        draw();
      };
      window.addEventListener('pointermove', move);
      window.addEventListener('pointerup', up);
      window.addEventListener('pointercancel', up);
      draw();
    });
    divider.addEventListener('dblclick', () => {
      ratio = 0.5; apply(); draw();
      try { localStorage.setItem(KEY, '0.5'); } catch (_) {}
    });
    window.addEventListener('resize', () => requestAnimationFrame(draw));
  }

  function bindToolbar() {
    const $ = id => document.getElementById(id);
    $('btn-new').onclick = () => {
      const cid = app.api.createCircuit();
      app.replaceCircuit(cid, 'untitled');
      app.log('created empty circuit', 'ok');
    };
    const sel = $('demo-select');
    const choices = app.api.demoList().map(d => ({ value: d.id, label: d.label }));
    [
      ['vse_router', 'FPGA netlist demo: VSE router (LUT4+FDCE)'],
      ['vse_sram_bank', 'FPGA netlist demo: VSE SRAM bank (BRAM)']
    ].forEach(([id, label]) => choices.push({ value: '__netlist__:' + id, label }));
    choices.forEach((ch, i) => {
      const opt = document.createElement('option');
      opt.value = ch.value;
      opt.textContent = `${i + 1}. ${ch.label}`;
      sel.appendChild(opt);
    });
    sel.onchange = () => {
      const v = sel.value;
      if (!v || v === '__current__') { app.setDropdown(null); return; }
      if (v.startsWith('__netlist__:')) app.loadNetlistDemo(v.slice('__netlist__:'.length));
      else app.loadDemo(v);
    };
    $('btn-step').onclick = () => app.doStep(1);
    $('btn-reset').onclick = () => {
      app.api.reset(app.root ? app.root.cid : app.model.cid);
      app.onChange();
    };
    $('btn-run').onclick = () => {
      app.running = !app.running;
      $('btn-run').textContent = app.running ? 'Pause' : 'Run';
      $('btn-run').classList.toggle('active', app.running);
      if (app.running) {
        const tick = () => {
          if (!app.running) return;
          app.doStep(1);
          app.timer = setTimeout(tick, Math.round(1000 / Number($('speed').value)));
        };
        tick();
      } else if (app.timer) clearTimeout(app.timer);
    };
    $('btn-save').onclick = () => app.saveLayout();
    $('btn-load').onclick = () => app.loadSavedLayout();
    $('btn-download').onclick = () => app.downloadJSON();
    $('btn-upload').onclick = () => $('file-input').click();
    $('file-input').onchange = e => {
      const file = e.target.files[0];
      if (!file) return;
      const reader = new FileReader();
      reader.onload = () => {
        try {
          const m = Model.Model.fromJSON(app.api, reader.result);
          app.replaceCircuit(m.cid, m.name, m);
          app.log('imported "' + m.name + '"', 'ok');
        } catch (err) { app.log('import failed: ' + err.message, 'err'); }
      };
      reader.readAsText(file);
      e.target.value = '';
    };
  }

  window.addEventListener('DOMContentLoaded', () => {
    Ohl.create().then(api => {
      app.api = api;
      const cid = api.createCircuit();
      app.model = new Model.Model(api, cid, 'nand-xor-starter');
      buildStarter();
      app.dashboard = new Dashboard(app);
      app.editor = new Editor(document.getElementById('circuit'), app);
      setInterval(() => {
        if (app.powered && !app.booting && app.editor) app.editor.redraw();
      }, 400); /* blink prompt cursor on the screen */
      app.terminal = new Terminal(app);
      app.memoryView = new MemoryView(app);
      app.fpgaPanel = FpgaPanel ? new FpgaPanel(app) : null;
      app.tsuPanel = TsuPanel ? new TsuPanel(app) : null;
      app.fabricPanel = FabricPanel ? new FabricPanel(app) : null;
      app.qpuPanel = QpuPanel ? new QpuPanel(app) : null;
      buildPalette(); bindTabs(); bindInspectorSplit(); bindToolbar(); buildKeyboard();
      app.setTool('select');
      app.refresh();
      app.editor.fitView();
      app.setDropdown(null);
      setStatus('WASM ready — ' + api.count(cid) + ' components', 'ready');
      /* Default landing circuit when opened from the extension / browser */
      app.loadDemo('cpu16_xpus').catch(err =>
        app.log('default circuit load failed: ' + err.message, 'err'));
    }).catch(err => {
      console.error(err);
      setStatus('WASM error: ' + err.message, 'error');
    });
  });
})(window);
