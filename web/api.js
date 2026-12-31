/* Plain-JS wrapper over the C/WASM handle API (wasm/ohl_api.c).
 * Matches core/signal.h: SIG_Z=0, SIG_0=1, SIG_1=2, SIG_X=3. */
(function (global) {
  'use strict';

  const KIND = {
    NAND: 0, NOT: 1, AND: 2, OR: 3, XOR: 4, NOR: 5, BUF: 6,
    DFF: 10, REG8: 11, RAM16: 20, DISK16: 21, BUS16: 22, DEC16: 23, SCREEN: 24, NPU: 25, GPU: 26,
    LUT4: 27, FDCE: 28, BRAM: 29,
    HALF_ADDER: 30, FULL_ADDER: 31, ADDER8_C: 32, ADDER16: 33, ALU16: 34,
    REG16: 35, PC16: 36, IR16: 37, REGFILE4X16: 38, CPU16: 40, FPGA: 41, TSU: 42,
    FABRIC: 43, QPU: 44
  };
  const SIG = { Z: 0, 0: 1, 1: 2, X: 3 };
  const ERR = { OK: 0, HANDLE: -1, ARG: -2, WIRE: -3, LOOP: -4, NOMEM: -5, STATE: -6 };
  const ERR_NAME = {};
  Object.keys(ERR).forEach(k => { ERR_NAME[ERR[k]] = k; });

  function check(rc, op) {
    if (rc < 0) throw new Error(op + ' failed: ' + (ERR_NAME[rc] || rc));
    return rc;
  }

  class Ohl {
    constructor(M) { this.M = M; check(M._ohl_api_init(), 'init'); }

    _str(s) {
      const len = this.M.lengthBytesUTF8(s) + 1;
      const ptr = this.M._malloc(len);
      this.M.stringToUTF8(s, ptr, len);
      return ptr;
    }

    createCircuit() { return check(this.M._ohl_circuit_create(), 'createCircuit'); }
    destroyCircuit(cid) { return check(this.M._ohl_circuit_destroy(cid), 'destroyCircuit'); }
    schedule(cid) { return check(this.M._ohl_circuit_schedule(cid), 'schedule'); }
    step(cid, n = 1) { return check(this.M._ohl_circuit_step(cid, n), 'step'); }
    settle(cid) { return check(this.M._ohl_circuit_settle(cid), 'settle'); }
    reset(cid) { return check(this.M._ohl_circuit_reset(cid), 'reset'); }
    cycles(cid) { return check(this.M._ohl_circuit_cycles(cid), 'cycles'); }
    count(cid) { return check(this.M._ohl_circuit_count(cid), 'count'); }
    wireCount(cid) { return check(this.M._ohl_circuit_wire_count(cid), 'wireCount'); }
    componentId(cid, i) { return check(this.M._ohl_circuit_component_id(cid, i), 'componentId'); }

    wire(cid, i) {
      const sp = this.M._malloc(16);
      const dp = sp + 8;
      const rc = this.M._ohl_circuit_wire(cid, i, sp, sp + 4, dp, dp + 4);
      const result = rc < 0 ? null : {
        src: this.M.getValue(sp, 'i32'), sp: this.M.getValue(sp + 4, 'i32'),
        dst: this.M.getValue(dp, 'i32'), dp: this.M.getValue(dp + 4, 'i32')
      };
      this.M._free(sp);
      if (rc < 0) check(rc, 'wire');
      return result;
    }

    add(cid, kind, name = '') {
      const p = this._str(name);
      const id = check(this.M._ohl_component_create(cid, kind, p), 'add');
      this.M._free(p);
      return id;
    }
    kind(id) { return check(this.M._ohl_component_kind(id), 'kind'); }
    owner(id) { return check(this.M._ohl_component_owner(id), 'owner'); }
    name(id) {
      const p = this.M._malloc(128);
      check(this.M._ohl_component_name(id, p, 128), 'name');
      const s = this.M.UTF8ToString(p);
      this.M._free(p);
      return s;
    }
    nIn(id) { return check(this.M._ohl_component_n_in(id), 'nIn'); }
    nOut(id) { return check(this.M._ohl_component_n_out(id), 'nOut'); }
    input(id, port) { return check(this.M._ohl_component_input(id, port), 'input'); }
    output(id, port) { return check(this.M._ohl_component_output(id, port), 'output'); }
    setInput(id, portOrSig, maybeSig) {
      const port = maybeSig === undefined ? 0 : portOrSig;
      const sig  = maybeSig === undefined ? portOrSig : maybeSig;
      return check(this.M._ohl_set_input(id, port, sig), 'setInput');
    }
    forceDff(id, sig) { return check(this.M._ohl_force_dff(id, sig), 'forceDff'); }
    forceReg8(id, value) { return check(this.M._ohl_force_reg8(id, value), 'forceReg8'); }
    connect(cid, src, sp, dst, dp) { return check(this.M._ohl_connect(cid, src, sp, dst, dp), 'connect'); }
    removeWire(cid, index) { return check(this.M._ohl_wire_remove(cid, index), 'removeWire'); }
    removeComponent(id) { return check(this.M._ohl_component_destroy(id), 'removeComponent'); }
    demoAdder(cid) { return check(this.M._ohl_demo_adder(cid), 'demoAdder'); }
    demoList() {
      const cap = 4096, ptr = this.M._malloc(cap);
      const len = check(this.M._ohl_demo_list_json(ptr, cap), 'demoList');
      const text = this.M.UTF8ToString(ptr, len);
      this.M._free(ptr);
      return JSON.parse(text);
    }
    loadDemo(cid, id) {
      const p = this._str(id);
      const rc = check(this.M._ohl_demo_load(cid, p), 'loadDemo');
      this.M._free(p);
      return rc;
    }

    /* Stage 1: 16-bit memory system */
    bus16Create(cid, name = '', drivers = 2) {
      const p = this._str(name);
      const id = check(this.M._ohl_bus16_create(cid, p, drivers), 'bus16Create');
      this.M._free(p);
      return id;
    }
    ram16Write(id, addr, value) { return check(this.M._ohl_ram16_write(id, addr, value), 'ram16Write'); }
    ram16Read(id, addr) { return check(this.M._ohl_ram16_read(id, addr), 'ram16Read'); }
    ram16LoadBlock(id, path, block, dstAddr, count) {
      const p = this._str(path);
      const rc = check(this.M._ohl_ram16_load_block(id, p, block, dstAddr, count), 'ram16LoadBlock');
      this.M._free(p);
      return rc;
    }
    disk16Load(id, path) {
      const p = this._str(path);
      const rc = check(this.M._ohl_disk16_load(id, p), 'disk16Load');
      this.M._free(p);
      return rc;
    }
    disk16Word(id, block, offset) { return check(this.M._ohl_disk16_word(id, block, offset), 'disk16Word'); }
    systemLoadDisk(ramId, diskId, path) {
      const p = this._str(path);
      const rc = check(this.M._ohl_system_load_disk(ramId, diskId, p), 'systemLoadDisk');
      this.M._free(p);
      return rc;
    }

    /* SCREEN16 character display */
    screenAttach(screenId, cpuId) { return check(this.M._ohl_screen_attach(screenId, cpuId), 'screenAttach'); }
    screenDetach(screenId) { return check(this.M._ohl_screen_detach(screenId), 'screenDetach'); }
    screenText(id, cap = 16384) {
      const ptr = this.M._malloc(cap);
      const len = check(this.M._ohl_screen_text(id, ptr, cap), 'screenText');
      const text = this.M.UTF8ToString(ptr, len);
      this.M._free(ptr);
      return text;
    }
    screenClear(id) { return check(this.M._ohl_screen_clear(id), 'screenClear'); }
    screenEcho(id, text) {
      const p = this._str(text);
      const rc = check(this.M._ohl_screen_echo(id, p), 'screenEcho');
      this.M._free(p);
      return rc;
    }
    screenBackspace(id) { return check(this.M._ohl_screen_backspace(id), 'screenBackspace'); }
    screenCharCount(id) { return check(this.M._ohl_screen_char_count(id), 'screenCharCount'); }
    npu4Result(id, row) { return check(this.M._ohl_npu4_result(id, row), 'npu4Result'); }
    gpu4Result(id, row) { return check(this.M._ohl_gpu4_result(id, row), 'gpu4Result'); }
    gpu4SetLanes(id, lanes) { return check(this.M._ohl_gpu4_set_lanes(id, lanes), 'gpu4SetLanes'); }
    gpu4Lanes(id) { return check(this.M._ohl_gpu4_lanes(id), 'gpu4Lanes'); }
    gpu4SetThreadBlocks(id, blocks) { return check(this.M._ohl_gpu4_set_thread_blocks(id, blocks), 'gpu4SetThreadBlocks'); }
    gpu4ThreadBlocks(id) { return check(this.M._ohl_gpu4_thread_blocks(id), 'gpu4ThreadBlocks'); }
    gpu4LanePeek(id, lane) { return check(this.M._ohl_gpu4_lane_peek(id, lane), 'gpu4LanePeek'); }
    gpu4SharedPeek(id, which, r, c) { return check(this.M._ohl_gpu4_shared_peek(id, which, r, c), 'gpu4SharedPeek'); }
    cpu16SetXpuMask(id, mask) { return check(this.M._ohl_cpu16_set_xpu_mask(id, mask), 'cpu16SetXpuMask'); }
    lut4SetTable(id, table) { return check(this.M._ohl_lut4_set_table(id, table), 'lut4SetTable'); }
    lut4GetTable(id) { return check(this.M._ohl_lut4_get_table(id), 'lut4GetTable'); }
    fpgaFfForce(id, sig) { return check(this.M._ohl_fpga_ff_force(id, sig), 'fpgaFfForce'); }
    bramCreate(cid, name, addrBits, width) {
      const p = this._str(name || '');
      const id = check(this.M._ohl_bram_create(cid, p, addrBits, width), 'bramCreate');
      this.M._free(p);
      return id;
    }
    bramWrite(id, addr, value) { return check(this.M._ohl_bram_write(id, addr, value), 'bramWrite'); }
    bramRead(id, addr) { return check(this.M._ohl_bram_read(id, addr), 'bramRead'); }
    fpgaLoadW(id, table) { return check(this.M._ohl_fpga_load_w(id, table), 'fpgaLoadW'); }
    fpgaLoadA(id, word) { return check(this.M._ohl_fpga_load_a(id, word), 'fpgaLoadA'); }
    fpgaExec(id, addr) { return check(this.M._ohl_fpga_exec(id, addr), 'fpgaExec'); }
    fpgaRead(id, addr) { return check(this.M._ohl_fpga_read(id, addr), 'fpgaRead'); }
    fpgaWrite(id, addr, word) { return check(this.M._ohl_fpga_write(id, addr, word), 'fpgaWrite'); }
    fpgaClear(id) { return check(this.M._ohl_fpga_clear(id), 'fpgaClear'); }
    fpgaResult(id) { return check(this.M._ohl_fpga_result(id), 'fpgaResult'); }
    fpgaDone(id) { return check(this.M._ohl_fpga_done(id), 'fpgaDone'); }
    fpgaTable(id) { return check(this.M._ohl_fpga_table(id), 'fpgaTable'); }
    fpgaWrPtr(id) { return check(this.M._ohl_fpga_wr_ptr(id), 'fpgaWrPtr'); }
    fpgaResetConfig(id) { return check(this.M._ohl_fpga_reset_config(id), 'fpgaResetConfig'); }
    fpgaSetLutTable(id, tile, table) { return check(this.M._ohl_fpga_set_lut_table(id, tile, table), 'fpgaSetLutTable'); }
    fpgaGetLutTable(id, tile) { return check(this.M._ohl_fpga_get_lut_table(id, tile), 'fpgaGetLutTable'); }
    fpgaSetLutIn(id, tile, pin, node) { return check(this.M._ohl_fpga_set_lut_in(id, tile, pin, node), 'fpgaSetLutIn'); }
    fpgaSetFfD(id, tile, node) { return check(this.M._ohl_fpga_set_ff_d(id, tile, node), 'fpgaSetFfD'); }
    fpgaSetFfCe(id, tile, node) { return check(this.M._ohl_fpga_set_ff_ce(id, tile, node), 'fpgaSetFfCe'); }
    fpgaSetFfClr(id, tile, node) { return check(this.M._ohl_fpga_set_ff_clr(id, tile, node), 'fpgaSetFfClr'); }
    fpgaSetOutBit(id, bit, node) { return check(this.M._ohl_fpga_set_out_bit(id, bit, node), 'fpgaSetOutBit'); }
    fpgaTick(id) { return check(this.M._ohl_fpga_tick(id), 'fpgaTick'); }
    fpgaEvalResult(id) { return check(this.M._ohl_fpga_eval_result(id), 'fpgaEvalResult'); }
    fpgaForceFf(id, tile, sig) { return check(this.M._ohl_fpga_force_ff(id, tile, sig), 'fpgaForceFf'); }
    fpgaFfValue(id, tile) { return check(this.M._ohl_fpga_ff_value(id, tile), 'fpgaFfValue'); }
    fpgaNodeValue(id, node) { return check(this.M._ohl_fpga_node_value(id, node), 'fpgaNodeValue'); }
    fpgaSetReg(id, value) { return check(this.M._ohl_fpga_set_reg(id, value), 'fpgaSetReg'); }
    fpgaGetReg(id) { return check(this.M._ohl_fpga_get_reg(id), 'fpgaGetReg'); }
    fpgaSetWrPtr(id, value) { return check(this.M._ohl_fpga_set_wr_ptr(id, value), 'fpgaSetWrPtr'); }
    fpgaSetRdPtr(id, value) { return check(this.M._ohl_fpga_set_rd_ptr(id, value), 'fpgaSetRdPtr'); }
    fpgaRdPtr(id) { return check(this.M._ohl_fpga_rd_ptr(id), 'fpgaRdPtr'); }
    tsuLoadW(id, word) { return check(this.M._ohl_tsu_load_w(id, word), 'tsuLoadW'); }
    tsuLoadA(id, word) { return check(this.M._ohl_tsu_load_a(id, word), 'tsuLoadA'); }
    tsuSetSeed(id, seed) { return check(this.M._ohl_tsu_set_seed(id, seed >>> 0), 'tsuSetSeed'); }
    tsuSeed(id) { return check(this.M._ohl_tsu_seed(id), 'tsuSeed'); }
    tsuClear(id) { return check(this.M._ohl_tsu_clear(id), 'tsuClear'); }
    tsuRun(id, sweeps, beta0, beta1) {
      return check(this.M._ohl_tsu_run(id, sweeps, beta0, beta1), 'tsuRun');
    }
    tsuRead(id, addr = 0) { return check(this.M._ohl_tsu_read(id, addr), 'tsuRead'); }
    tsuState(id) { return check(this.M._ohl_tsu_state(id), 'tsuState'); }
    /* Energy is signed; bypass the negative-error check. */
    tsuEnergy(id) { return this.M._ohl_tsu_energy(id); }
    tsuDone(id) { return check(this.M._ohl_tsu_done(id), 'tsuDone'); }
    tsuCycles(id) { return check(this.M._ohl_tsu_cycles(id), 'tsuCycles'); }
    fabricReset(id) { return check(this.M._ohl_fabric_reset(id), 'fabricReset'); }
    fabricSetLut(id, tile, table) { return check(this.M._ohl_fabric_set_lut(id, tile, table), 'fabricSetLut'); }
    fabricGetLut(id, tile) { return check(this.M._ohl_fabric_get_lut(id, tile), 'fabricGetLut'); }
    fabricSetLutIn(id, tile, pin, node) { return check(this.M._ohl_fabric_set_lut_in(id, tile, pin, node), 'fabricSetLutIn'); }
    fabricSetFfD(id, tile, node) { return check(this.M._ohl_fabric_set_ff_d(id, tile, node), 'fabricSetFfD'); }
    fabricSetFfCe(id, tile, node) { return check(this.M._ohl_fabric_set_ff_ce(id, tile, node), 'fabricSetFfCe'); }
    fabricSetFfClr(id, tile, node) { return check(this.M._ohl_fabric_set_ff_clr(id, tile, node), 'fabricSetFfClr'); }
    fabricSetOut(id, outPin, node) { return check(this.M._ohl_fabric_set_out(id, outPin, node), 'fabricSetOut'); }
    fabricForceFf(id, tile, sig) { return check(this.M._ohl_fabric_force_ff(id, tile, sig), 'fabricForceFf'); }
    fabricGetFf(id, tile) { return check(this.M._ohl_fabric_get_ff(id, tile), 'fabricGetFf'); }
    fabricNodeValue(id, node) { return check(this.M._ohl_fabric_node_value(id, node), 'fabricNodeValue'); }
    qpuReset(id) { return check(this.M._ohl_qpu_reset(id), 'qpuReset'); }
    qpuSetSeed(id, seed) { return check(this.M._ohl_qpu_set_seed(id, seed >>> 0), 'qpuSetSeed'); }
    qpuSetNoise(id, permille) { return check(this.M._ohl_qpu_set_noise(id, permille), 'qpuSetNoise'); }
    qpuH(id, q) { return check(this.M._ohl_qpu_gate_h(id, q), 'qpuH'); }
    qpuX(id, q) { return check(this.M._ohl_qpu_gate_x(id, q), 'qpuX'); }
    qpuZ(id, q) { return check(this.M._ohl_qpu_gate_z(id, q), 'qpuZ'); }
    qpuRz(id, q, angle) { return check(this.M._ohl_qpu_gate_rz(id, q, angle), 'qpuRz'); }
    qpuCnot(id, c, t) { return check(this.M._ohl_qpu_gate_cnot(id, c, t), 'qpuCnot'); }
    qpuApplyEncoded(id, word) { return check(this.M._ohl_qpu_apply_encoded(id, word), 'qpuApplyEncoded'); }
    qpuMeasure(id) { return check(this.M._ohl_qpu_measure(id), 'qpuMeasure'); }
    qpuMeasured(id) { return check(this.M._ohl_qpu_measured(id), 'qpuMeasured'); }
    qpuProbability(id, state) { return check(this.M._ohl_qpu_probability_q16(id, state), 'qpuProbability'); }
    qpuBlochZ(id, q) { return this.M._ohl_qpu_bloch_z_q14(id, q) - 32768; }
    qpuAmplitude(id, state, imag) { return this.M._ohl_qpu_amplitude(id, state, imag) - 32768; }
    qpuBell(id) { return check(this.M._ohl_qpu_bell(id), 'qpuBell'); }
    qpuDeutschJozsa(id, balanced) { return check(this.M._ohl_qpu_deutsch_jozsa(id, balanced), 'qpuDeutschJozsa'); }
    qpuGrover2(id, marked) { return check(this.M._ohl_qpu_grover2(id, marked), 'qpuGrover2'); }
    qpuDone(id) { return check(this.M._ohl_qpu_done(id), 'qpuDone'); }
    qpuCycles(id) { return check(this.M._ohl_qpu_cycles(id), 'qpuCycles'); }

    /* Hierarchy inspection: read-only subcircuit views */
    hasSubcircuit(id) { return this.M._ohl_compound_has_sub(id) === 1; }
    openView(id) { return check(this.M._ohl_compound_view(id), 'openView'); }
    closeViews() { return check(this.M._ohl_close_views(), 'closeViews'); }

    /* Stage 2: compound components and 16-bit sequential elements */
    compoundCount(id) { return check(this.M._ohl_compound_count(id), 'compoundCount'); }
    reg16Force(id, value) { return check(this.M._ohl_reg16_force(id, value), 'reg16Force'); }
    reg16Value(id) { return check(this.M._ohl_reg16_value(id), 'reg16Value'); }
    pc16Force(id, value) { return check(this.M._ohl_pc16_force(id, value), 'pc16Force'); }
    pc16Value(id) { return check(this.M._ohl_pc16_value(id), 'pc16Value'); }
    regfileForce(id, reg, value) { return check(this.M._ohl_regfile4x16_force(id, reg, value), 'regfileForce'); }
    regfileValue(id, reg) { return check(this.M._ohl_regfile4x16_value(id, reg), 'regfileValue'); }

    /* Stage 3: OHL-16 CPU */
    cpu16LoadDisk(id, path) {
      const p = this._str(path);
      const rc = check(this.M._ohl_cpu16_load_disk(id, p), 'cpu16LoadDisk');
      this.M._free(p);
      return rc;
    }
    cpu16BootEmbedded(id) { return check(this.M._ohl_cpu16_boot_embedded(id), 'cpu16BootEmbedded'); }
    cpu16PowerOn(id) { return check(this.M._ohl_cpu16_power_on(id), 'cpu16PowerOn'); }
    cpu16FeedStdin(id, text) {
      const p = this._str(text);
      const rc = check(this.M._ohl_cpu16_feed_stdin(id, p), 'cpu16FeedStdin');
      this.M._free(p);
      return rc;
    }
    cpu16WriteMem(id, addr, value) { return check(this.M._ohl_cpu16_write_mem(id, addr, value), 'cpu16WriteMem'); }
    cpu16ReadMem(id, addr) { return check(this.M._ohl_cpu16_read_mem(id, addr), 'cpu16ReadMem'); }
    cpu16DiskWord(id, index) { return check(this.M._ohl_cpu16_disk_word(id, index), 'cpu16DiskWord'); }
    cpu16SetReg(id, reg, value) { return check(this.M._ohl_cpu16_set_reg(id, reg, value), 'cpu16SetReg'); }
    cpu16GetReg(id, reg) { return check(this.M._ohl_cpu16_get_reg(id, reg), 'cpu16GetReg'); }
    cpu16Step(id, count = 1) { return check(this.M._ohl_cpu16_step(id, count), 'cpu16Step'); }
    cpu16Halted(id) { return check(this.M._ohl_cpu16_halted(id), 'cpu16Halted'); }
    cpu16Pc(id) { return check(this.M._ohl_cpu16_pc(id), 'cpu16Pc'); }
    cpu16OutChar(id) { return check(this.M._ohl_cpu16_out_char(id), 'cpu16OutChar'); }
    cpu16SetInChar(id, ch) { return check(this.M._ohl_cpu16_set_in_char(id, ch), 'cpu16SetInChar'); }
    cpu16SetStdin(id, text) {
      const p = this._str(text);
      const rc = check(this.M._ohl_cpu16_set_stdin(id, p), 'cpu16SetStdin');
      this.M._free(p);
      return rc;
    }
    cpu16Console(id, cap = 8192) {
      const ptr = this.M._malloc(cap);
      const len = check(this.M._ohl_cpu16_console(id, ptr, cap), 'cpu16Console');
      const text = this.M.UTF8ToString(ptr, len);
      this.M._free(ptr);
      return text;
    }
    cpu16SetTrapHandler(id, code, addr) { return check(this.M._ohl_cpu16_set_trap_handler(id, code, addr), 'cpu16SetTrapHandler'); }
    cpu16Cycles(id) { return check(this.M._ohl_cpu16_cycles(id), 'cpu16Cycles'); }
    cpu16Instructions(id) { return check(this.M._ohl_cpu16_instructions(id), 'cpu16Instructions'); }

    /* Returns { order: [id...], states: Map<id, {in:[], out:[]}> } */
    snapshot(cid) {
      const n = this.count(cid);
      const order = [];
      let total = 0;
      for (let i = 0; i < n; i++) {
        const id = this.componentId(cid, i);
        order.push(id);
        total += 2 + this.nIn(id) + this.nOut(id);
      }
      const ptr = this.M._malloc(total);
      const got = check(this.M._ohl_signal_buffer(cid, ptr, total), 'signalBuffer');
      const bytes = new Uint8Array(this.M.HEAPU8.buffer, ptr, got);
      const states = new Map();
      let p = 0;
      for (const id of order) {
        const ni = bytes[p++], no = bytes[p++];
        const ins = [], outs = [];
        for (let j = 0; j < ni; j++) ins.push(bytes[p++]);
        for (let j = 0; j < no; j++) outs.push(bytes[p++]);
        states.set(id, { in: ins, out: outs });
      }
      this.M._free(ptr);
      return { order, states };
    }

    toJSON(cid) {
      let cap = 8192;
      for (;;) {
        const ptr = this.M._malloc(cap);
        const len = this.M._ohl_circuit_to_json(cid, ptr, cap);
        if (len === ERR.NOMEM) {
          this.M._free(ptr);
          cap *= 2;
          if (cap > 1 << 22) throw new Error('circuit too large for JSON export');
          continue;
        }
        check(len, 'toJSON');
        const text = this.M.UTF8ToString(ptr, len);
        this.M._free(ptr);
        return text;
      }
    }
  }

  global.Ohl = { KIND, SIG, ERR, create: () => new Promise((resolve, reject) => {
    if (typeof global.createOHLModule !== 'function') {
      reject(new Error('ohl.js not loaded — run "make wasm" first'));
      return;
    }
    global.createOHLModule().then(M => resolve(new Ohl(M)), reject);
  }) };
})(window);
