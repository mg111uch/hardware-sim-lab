/* Browser OHL netlist loader: parse .net text from fpga/vse_netlist.py into a
 * live OHL circuit + Model (LUT4 / FDCE / BRAM / FULL_ADDER / gates). */
(function (global) {
  'use strict';
  const { KIND, SIG } = global.Ohl;
  const { Model } = global.Model;

  const KIND_BY_NAME = {
    BUF: KIND.BUF, NOT: KIND.NOT, AND: KIND.AND, OR: KIND.OR,
    XOR: KIND.XOR, NAND: KIND.NAND, NOR: KIND.NOR,
    LUT4: KIND.LUT4, FDCE: KIND.FDCE, BRAM: KIND.BRAM,
    HALF_ADDER: KIND.HALF_ADDER, FULL_ADDER: KIND.FULL_ADDER,
    DFF: KIND.DFF, REG8: KIND.REG8, RAM16: KIND.RAM16
  };

  function parse(api, text, label = 'netlist') {
    const cid = api.createCircuit();
    try {
      const model = new Model(api, cid, label);
      const ids = new Map();
      const lines = text.split(/\r?\n/);
      for (const rawLine of lines) {
        const line = rawLine.replace(/#.*$/, '').trim();
        if (!line) continue;
        const t = line.split(/\s+/);
        const cmd = t[0];
        if (cmd === 'NETLIST' || cmd === 'MODULE') continue;
        if (cmd === 'COMPONENT') {
          if (t.length < 3) throw new Error('bad COMPONENT line: ' + line);
          const name = t[1], kindName = t[2], args = t.slice(3);
          const code = KIND_BY_NAME[kindName];
          if (code === undefined)
            throw new Error('unknown netlist component kind: ' + kindName);
          let id;
          if (code === KIND.BRAM && args.length >= 2) {
            const ab = Number(args[0]), width = Number(args[1]);
            if (!Number.isInteger(ab) || !Number.isInteger(width))
              throw new Error('bad BRAM args: ' + line);
            id = (ab === 8 && width === 16)
              ? api.add(cid, code, name)
              : api.bramCreate(cid, name, ab, width);
          } else {
            id = api.add(cid, code, name);
            if (code === KIND.LUT4 && args.length >= 1) {
              const table = Number(args[0]);
              if (!Number.isInteger(table) || table < 0 || table > 0xFFFF)
                throw new Error('bad LUT4 table: ' + line);
              api.lut4SetTable(id, table);
            }
          }
          ids.set(name, id);
        } else if (cmd === 'CONST') {
          if (t.length < 3) throw new Error('bad CONST line: ' + line);
          const id = ids.get(t[1]);
          if (!id) throw new Error('CONST unknown component: ' + t[1]);
          api.setInput(id, Number(t[2]) ? SIG['1'] : SIG['0']);
        } else if (cmd === 'WIRE') {
          if (t.length < 5) throw new Error('bad WIRE line: ' + line);
          const src = ids.get(t[1]), dst = ids.get(t[3]);
          if (!src || !dst)
            throw new Error('WIRE unknown component: ' + line);
          api.connect(cid, src, Number(t[2]), dst, Number(t[4]));
        } else {
          throw new Error('unknown netlist directive: ' + cmd);
        }
      }
      if (!ids.size) throw new Error('netlist has no components');
      api.settle(cid);
      model.autoLayout();
      return model;
    } catch (err) {
      try { api.destroyCircuit(cid); } catch (_) { /* already gone */ }
      throw err;
    }
  }

  async function fetchNetlist(url) {
    const resp = await fetch(url);
    if (!resp.ok) throw new Error('fetch ' + url + ' failed (' + resp.status + ')');
    return resp.text();
  }

  global.OhlNetlist = { parse, fetchNetlist };
})(window);
