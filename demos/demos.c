#include "demos.h"
#include "fpga_fabric.h"
#include "ohl_api.h"
#include "signal.h"

#include <stdio.h>
#include <string.h>

static const OhlDemo DEMOS[] = {
    { "half_adder",      "Half adder from 5 individual NAND gates" },
    { "xor_dff",         "Starter: 4-NAND XOR + DFF" },
    { "fpga_lut4",       "FPGA LUT4 table demo (XOR truth table, waveform probe)" },
    { "fpga_fdce",       "FPGA FDCE flip-flop demo (D/CE/CLR + Step clock)" },
    { "fpga_toggle",     "FPGA toggle flip-flop demo (LUT feedback / divide-by-2)" },
    { "fpga_counter2",   "FPGA 2-bit counter demo (two LUT+FDCE toggle stages)" },
    { "fpga_fabric",     "FPGA programmable fabric demo (full adder in one fabric)" },
    { "full_adder",      "Compound full adder" },
    { "adder8_nand",     "8-bit NAND adder (143 gates)" },
    { "adder8_compound", "8-bit compound adder" },
    { "alu16",           "16-bit ALU (ADD/SUB/AND/OR/XOR)" },
    { "regfile_pc",      "16-bit register file + PC" },
    { "memory_system",   "16-bit RAM + bus + disk controller" },
    { "cpu16_program",   "OHL-16 CPU running program.asm" },
    { "cpu16_xpus",      "CPU16 + SCREEN + NPU4 + GPU4 + FPGA + TSU + QPU (complete circuit)" },
};
static const size_t N_DEMOS = sizeof(DEMOS) / sizeof(DEMOS[0]);

const OhlDemo *ohl_demo_list(size_t *count)
{
    if (count) *count = N_DEMOS;
    return DEMOS;
}

int ohl_demo_catalog_json(char *buf, int cap)
{
    if (!buf || cap <= 0) return OHL_ERR_ARG;
    int pos = snprintf(buf, (size_t)cap, "[");
    for (size_t i = 0; i < N_DEMOS; i++) {
        int n = snprintf(buf + pos, (size_t)(cap - pos), "%s{\"id\":\"%s\",\"label\":\"%s\"}",
                         i ? "," : "", DEMOS[i].id, DEMOS[i].label);
        if (n < 0 || pos + n >= cap) return OHL_ERR_NOMEM;
        pos += n;
    }
    int n = snprintf(buf + pos, (size_t)(cap - pos), "]");
    if (n < 0 || pos + n >= cap) return OHL_ERR_NOMEM;
    return pos + n;
}

static void wire(int cid, int s, int sp, int d, int dp)
{
    (void)ohl_connect(cid, s, sp, d, dp);
}
static void set_bit(int comp, int base, int bit, int v)
{
    (void)ohl_set_input(comp, base + bit, v ? SIG_1 : SIG_0);
}

static int demo_half_adder(int cid)
{
    /* Flat gate-level half adder: SUM = a XOR b, CARRY = a AND b,
     * built from 5 individual NAND gates (same topology as HALF_ADDER). */
    int a  = ohl_component_create(cid, OHL_K_BUF, "a");
    int b  = ohl_component_create(cid, OHL_K_BUF, "b");
    int n0 = ohl_component_create(cid, OHL_K_NAND, "nand_0");
    int n1 = ohl_component_create(cid, OHL_K_NAND, "nand_1");
    int n2 = ohl_component_create(cid, OHL_K_NAND, "nand_2");
    int s  = ohl_component_create(cid, OHL_K_NAND, "sum");
    int c  = ohl_component_create(cid, OHL_K_NAND, "carry");
    int so = ohl_component_create(cid, OHL_K_BUF, "sum_out");
    int co = ohl_component_create(cid, OHL_K_BUF, "carry_out");
    wire(cid, a, 0, n0, 0);  wire(cid, b, 0, n0, 1);
    wire(cid, a, 0, n1, 0);  wire(cid, n0, 0, n1, 1);
    wire(cid, b, 0, n2, 0);  wire(cid, n0, 0, n2, 1);
    wire(cid, n1, 0, s, 0);  wire(cid, n2, 0, s, 1);
    wire(cid, n0, 0, c, 0);  wire(cid, n0, 0, c, 1);
    wire(cid, s, 0, so, 0);  wire(cid, c, 0, co, 0);
    (void)ohl_set_input(a, 0, SIG_1);
    (void)ohl_set_input(b, 0, SIG_1);
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_xor_dff(int cid)
{
    int a  = ohl_component_create(cid, OHL_K_BUF, "a");
    int b  = ohl_component_create(cid, OHL_K_BUF, "b");
    int n1 = ohl_component_create(cid, OHL_K_NAND, "n1");
    int n2 = ohl_component_create(cid, OHL_K_NAND, "n2");
    int n3 = ohl_component_create(cid, OHL_K_NAND, "n3");
    int n4 = ohl_component_create(cid, OHL_K_NAND, "xor_out");
    int q  = ohl_component_create(cid, OHL_K_DFF, "q");
    wire(cid, a, 0, n1, 0); wire(cid, b, 0, n1, 1);
    wire(cid, a, 0, n2, 0); wire(cid, n1, 0, n2, 1);
    wire(cid, b, 0, n3, 0); wire(cid, n1, 0, n3, 1);
    wire(cid, n2, 0, n4, 0); wire(cid, n3, 0, n4, 1);
    wire(cid, n4, 0, q, 0);
    (void)ohl_set_input(a, 0, SIG_1);
    (void)ohl_set_input(b, 0, SIG_0);
    (void)ohl_circuit_step(cid, 1);
    return OHL_OK;
}

static int demo_fpga_lut4(int cid)
{
    /* LUT4 truth-table lab: 4 BUF inputs -> LUT4 (0x6666 = in0 XOR in1).
     * Toggle inputs in Inspector, double-click "lut" to pin output[0] to
     * the Waveform tab, then Step/click to record the trace. */
    int i0 = ohl_component_create(cid, OHL_K_BUF, "in0");
    int i1 = ohl_component_create(cid, OHL_K_BUF, "in1");
    int i2 = ohl_component_create(cid, OHL_K_BUF, "in2");
    int i3 = ohl_component_create(cid, OHL_K_BUF, "in3");
    int lut = ohl_component_create(cid, OHL_K_LUT4, "lut");
    if (i0 < 0 || i1 < 0 || i2 < 0 || i3 < 0 || lut < 0) return OHL_ERR_NOMEM;
    wire(cid, i0, 0, lut, 0);
    wire(cid, i1, 0, lut, 1);
    wire(cid, i2, 0, lut, 2);
    wire(cid, i3, 0, lut, 3);
    (void)ohl_lut4_set_table(lut, 0x6666);
    (void)ohl_set_input(i0, 0, SIG_1);
    (void)ohl_set_input(i1, 0, SIG_0);
    (void)ohl_set_input(i2, 0, SIG_0);
    (void)ohl_set_input(i3, 0, SIG_0);
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_fpga_fdce(int cid)
{
    /* FDCE lab: D/CE/CLR inputs -> flip-flop Q. Toggle d, click Step 1 to
     * clock Q (only updates when CE=1 and CLR=0). */
    int d = ohl_component_create(cid, OHL_K_BUF, "d");
    int ce = ohl_component_create(cid, OHL_K_BUF, "ce");
    int clr = ohl_component_create(cid, OHL_K_BUF, "clr");
    int q = ohl_component_create(cid, OHL_K_FDCE, "q");
    if (d < 0 || ce < 0 || clr < 0 || q < 0) return OHL_ERR_NOMEM;
    wire(cid, d, 0, q, 0);
    wire(cid, ce, 0, q, 1);
    wire(cid, clr, 0, q, 2);
    (void)ohl_set_input(d, 0, SIG_0);
    (void)ohl_set_input(ce, 0, SIG_1);
    (void)ohl_set_input(clr, 0, SIG_0);
    (void)ohl_fpga_ff_force(q, SIG_0);
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_fpga_toggle(int cid)
{
    /* T flip-flop: Q -> LUT(0x5555 = NOT in0) -> FDCE.D, so Q toggles each
     * clock edge (divide-by-2). Unused LUT inputs tied to zero BUF. */
    int q = ohl_component_create(cid, OHL_K_FDCE, "q");
    int lut = ohl_component_create(cid, OHL_K_LUT4, "not_q");
    int ce = ohl_component_create(cid, OHL_K_BUF, "ce");
    int clr = ohl_component_create(cid, OHL_K_BUF, "clr");
    int z = ohl_component_create(cid, OHL_K_BUF, "zero");
    if (q < 0 || lut < 0 || ce < 0 || clr < 0 || z < 0) return OHL_ERR_NOMEM;
    wire(cid, q, 0, lut, 0);
    wire(cid, z, 0, lut, 1);
    wire(cid, z, 0, lut, 2);
    wire(cid, z, 0, lut, 3);
    wire(cid, lut, 0, q, 0);
    wire(cid, ce, 0, q, 1);
    wire(cid, clr, 0, q, 2);
    (void)ohl_lut4_set_table(lut, 0x5555);
    (void)ohl_set_input(ce, 0, SIG_1);
    (void)ohl_set_input(clr, 0, SIG_0);
    (void)ohl_set_input(z, 0, SIG_0);
    (void)ohl_fpga_ff_force(q, SIG_0);
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_fpga_counter2(int cid)
{
    /* 2-bit synchronous binary counter: Q0 toggles every clock; Q1 toggles
     * when Q0=1 (CE1 = Q0). Each stage is LUT(NOT Q) -> FDCE.D feedback. */
    int zero = ohl_component_create(cid, OHL_K_BUF, "zero");
    int one = ohl_component_create(cid, OHL_K_BUF, "one");
    int not_q0 = ohl_component_create(cid, OHL_K_LUT4, "not_q0");
    int not_q1 = ohl_component_create(cid, OHL_K_LUT4, "not_q1");
    int q0 = ohl_component_create(cid, OHL_K_FDCE, "q0");
    int q1 = ohl_component_create(cid, OHL_K_FDCE, "q1");
    if (zero < 0 || one < 0 || not_q0 < 0 || not_q1 < 0 || q0 < 0 || q1 < 0)
        return OHL_ERR_NOMEM;
    wire(cid, q0, 0, not_q0, 0);
    wire(cid, zero, 0, not_q0, 1);
    wire(cid, zero, 0, not_q0, 2);
    wire(cid, zero, 0, not_q0, 3);
    wire(cid, not_q0, 0, q0, 0);   /* D0 = NOT Q0 */
    wire(cid, one, 0, q0, 1);      /* CE0 = 1 */
    wire(cid, zero, 0, q0, 2);     /* CLR0 = 0 */

    wire(cid, q1, 0, not_q1, 0);
    wire(cid, zero, 0, not_q1, 1);
    wire(cid, zero, 0, not_q1, 2);
    wire(cid, zero, 0, not_q1, 3);
    wire(cid, not_q1, 0, q1, 0);   /* D1 = NOT Q1 */
    wire(cid, q0, 0, q1, 1);       /* CE1 = Q0 */
    wire(cid, zero, 0, q1, 2);     /* CLR1 = 0 */
    (void)ohl_lut4_set_table(not_q0, 0x5555);
    (void)ohl_lut4_set_table(not_q1, 0x5555);
    (void)ohl_set_input(zero, 0, SIG_0);
    (void)ohl_set_input(one, 0, SIG_1);
    (void)ohl_fpga_ff_force(q0, SIG_0);
    (void)ohl_fpga_ff_force(q1, SIG_0);
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_fpga_fabric(int cid)
{
    /* One reusable FABRIC block programmed as a full adder:
     * a,b,cin -> fabric in0..2; tile0=parity (sum), tile1=majority (carry). */
    int a = ohl_component_create(cid, OHL_K_BUF, "a");
    int b = ohl_component_create(cid, OHL_K_BUF, "b");
    int cin = ohl_component_create(cid, OHL_K_BUF, "cin");
    int fab = ohl_component_create(cid, OHL_K_FABRIC, "fabric");
    if (a < 0 || b < 0 || cin < 0 || fab < 0) return OHL_ERR_NOMEM;
    wire(cid, a, 0, fab, 0);
    wire(cid, b, 0, fab, 1);
    wire(cid, cin, 0, fab, 2);
    (void)ohl_fabric_reset(fab);
    (void)ohl_fabric_set_lut(fab, 0, 0x6996);
    (void)ohl_fabric_set_lut(fab, 1, 0x00E8);
    for (int t = 0; t < 2; t++) {
        for (int k = 0; k < 3; k++)
            (void)ohl_fabric_set_lut_in(fab, t, k, k);
        (void)ohl_fabric_set_lut_in(fab, t, 3, FABRIC_NODE_ZERO);
    }
    for (int o = 0; o < FABRIC_NOUT; o++)
        (void)ohl_fabric_set_out(fab, o, FABRIC_NODE_ZERO);
    (void)ohl_fabric_set_out(fab, 0, FABRIC_LUT_BASE + 0);
    (void)ohl_fabric_set_out(fab, 1, FABRIC_LUT_BASE + 1);
    (void)ohl_set_input(a, 0, SIG_1);
    (void)ohl_set_input(b, 0, SIG_1);
    (void)ohl_set_input(cin, 0, SIG_0);
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_full_adder(int cid)
{
    int a = ohl_component_create(cid, OHL_K_BUF, "a");
    int b = ohl_component_create(cid, OHL_K_BUF, "b");
    int ci = ohl_component_create(cid, OHL_K_BUF, "cin");
    int fa = ohl_component_create(cid, OHL_K_FULL_ADDER, "full_adder");
    wire(cid, a, 0, fa, 0); wire(cid, b, 0, fa, 1); wire(cid, ci, 0, fa, 2);
    (void)ohl_set_input(a, 0, SIG_1);
    (void)ohl_set_input(b, 0, SIG_1);
    (void)ohl_set_input(ci, 0, SIG_0);
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_adder8_nand(int cid)
{
    int rc = ohl_demo_adder(cid); /* builds 143 NAND/BUF adder */
    if (rc < 0) return rc;
    for (int i = 0; i < 8; i++) {
        char name[24];
        snprintf(name, sizeof(name), "add_a%d", i);
        int id = ohl_find_component(cid, name);
        if (id > 0) (void)ohl_set_input(id, 0, ((0x5A >> i) & 1) ? SIG_1 : SIG_0);
        snprintf(name, sizeof(name), "add_b%d", i);
        id = ohl_find_component(cid, name);
        if (id > 0) (void)ohl_set_input(id, 0, ((0x3C >> i) & 1) ? SIG_1 : SIG_0);
    }
    (void)ohl_circuit_step(cid, 1);
    return OHL_OK;
}

static int demo_adder8_compound(int cid)
{
    int abuf[8], bbuf[8];
    char name[24];
    for (int i = 0; i < 8; i++) {
        snprintf(name, sizeof(name), "a%d", i); abuf[i] = ohl_component_create(cid, OHL_K_BUF, name);
        snprintf(name, sizeof(name), "b%d", i); bbuf[i] = ohl_component_create(cid, OHL_K_BUF, name);
    }
    int cin = ohl_component_create(cid, OHL_K_BUF, "cin");
    int ad = ohl_component_create(cid, OHL_K_ADDER8_C, "adder8");
    for (int i = 0; i < 8; i++) {
        wire(cid, abuf[i], 0, ad, i);
        wire(cid, bbuf[i], 0, ad, 8 + i);
        (void)ohl_set_input(abuf[i], 0, ((0x5A >> i) & 1) ? SIG_1 : SIG_0);
        (void)ohl_set_input(bbuf[i], 0, ((0x3C >> i) & 1) ? SIG_1 : SIG_0);
    }
    wire(cid, cin, 0, ad, 16);
    (void)ohl_set_input(cin, 0, SIG_0);
    (void)ohl_circuit_step(cid, 1);
    return OHL_OK;
}

static int demo_alu16(int cid)
{
    int abuf[16], bbuf[16], opbuf[3];
    char name[24];
    for (int i = 0; i < 16; i++) {
        snprintf(name, sizeof(name), "a%d", i); abuf[i] = ohl_component_create(cid, OHL_K_BUF, name);
        snprintf(name, sizeof(name), "b%d", i); bbuf[i] = ohl_component_create(cid, OHL_K_BUF, name);
    }
    for (int i = 0; i < 3; i++) {
        snprintf(name, sizeof(name), "op%d", i); opbuf[i] = ohl_component_create(cid, OHL_K_BUF, name);
    }
    int cin = ohl_component_create(cid, OHL_K_BUF, "cin");
    int alu = ohl_component_create(cid, OHL_K_ALU16, "alu16");
    for (int i = 0; i < 16; i++) {
        wire(cid, abuf[i], 0, alu, i);
        wire(cid, bbuf[i], 0, alu, 16 + i);
        set_bit(abuf[i], 0, 0, (0x1234 >> i) & 1);
        set_bit(bbuf[i], 0, 0, (0x5678 >> i) & 1);
    }
    for (int i = 0; i < 3; i++) wire(cid, opbuf[i], 0, alu, 32 + i);
    wire(cid, cin, 0, alu, 35);
    (void)ohl_set_input(cin, 0, SIG_0);
    (void)ohl_circuit_step(cid, 1);
    return OHL_OK;
}

static int demo_regfile_pc(int cid)
{
    int rf = ohl_component_create(cid, OHL_K_REGFILE4X16, "regfile");
    int pc = ohl_component_create(cid, OHL_K_PC16, "pc16");
    int r  = ohl_component_create(cid, OHL_K_REG16, "reg16");
    int sa0 = ohl_component_create(cid, OHL_K_BUF, "src_a0");
    int sa1 = ohl_component_create(cid, OHL_K_BUF, "src_a1");
    int oea = ohl_component_create(cid, OHL_K_BUF, "oe_a");
    int inc = ohl_component_create(cid, OHL_K_BUF, "inc");

    wire(cid, sa0, 0, rf, 19); wire(cid, sa1, 0, rf, 20); wire(cid, oea, 0, rf, 23);
    wire(cid, inc, 0, pc, 17);
    (void)ohl_set_input(sa0, 0, SIG_0); (void)ohl_set_input(sa1, 0, SIG_1); /* r2 */
    (void)ohl_set_input(oea, 0, SIG_1); (void)ohl_set_input(inc, 0, SIG_1);
    (void)ohl_regfile4x16_force(rf, 2, 0xCAFE);
    (void)ohl_pc16_force(pc, 0x0100);
    (void)ohl_reg16_force(r, 0xBEEF);
    (void)ohl_circuit_step(cid, 1);
    return OHL_OK;
}

static int demo_memory_system(int cid)
{
    int ram  = ohl_component_create(cid, OHL_K_RAM16, "ram16");
    int disk = ohl_component_create(cid, OHL_K_DISK16, "disk16");
    int bus  = ohl_bus16_create(cid, "bus16", 2);
    int dec  = ohl_component_create(cid, OHL_K_DEC16, "dec16");
    int addr = ohl_component_create(cid, OHL_K_BUF, "addr");

    if (ohl_system_load_disk(ram, disk, "basics-OS/disk.img") != OHL_OK) {
        /* Browser without disk.img mounted: show representative boot words */
        (void)ohl_ram16_write(ram, 0, 0x104F);
        (void)ohl_ram16_write(ram, 1, 0x8001);
        (void)ohl_ram16_write(ram, 128, 3);
    }
    /* Connect RAM and disk controller outputs onto the 16-bit shared bus */
    for (int i = 0; i < 16; i++) {
        wire(cid, ram, i, bus, i);
        wire(cid, disk, i, bus, 16 + i);
    }
    wire(cid, addr, 0, dec, 0);
    (void)ohl_set_input(addr, 0, SIG_0);
    (void)ohl_set_input(disk, 0, SIG_1); /* reg_sel = 3 (status) */
    (void)ohl_set_input(disk, 1, SIG_1);
    (void)ohl_set_input(disk, 19, SIG_1); /* disk oe = 1 */
    (void)ohl_circuit_settle(cid);
    return OHL_OK;
}

static int demo_cpu16_program(int cid)
{
    int cpu = ohl_component_create(cid, OHL_K_CPU16, "cpu16");
    /* program.asm: LOAD R0, 5; MUL R0, 3; PRINT R0; HALT */
    uint16_t prog[] = { 0x1005, 0x9003, 0x2000, 0x0000 };
    for (int i = 0; i < 4; i++)
        (void)ohl_cpu16_write_mem(cpu, (uint16_t)i, prog[i]);
    (void)ohl_cpu16_step(cpu, 4);
    return OHL_OK;
}

/* Complete all-XPU circuit: CPU16 controls NPU4 and GPU4 over separate buses
 * and drives SCREEN16; each XPU has its own bezel power switch in the UI. */
static int demo_cpu16_xpus(int cid)
{
    int cpu = ohl_component_create(cid, OHL_K_CPU16, "cpu16");
    int scr = ohl_component_create(cid, OHL_K_SCREEN, "screen");
    int npu = ohl_component_create(cid, OHL_K_NPU4, "npu4");
    int gpu = ohl_component_create(cid, OHL_K_GPU4, "gpu4");
    int fpga = ohl_component_create(cid, OHL_K_FPGA, "fpga");
    int tsu = ohl_component_create(cid, OHL_K_TSU, "tsu");
    int qpu = ohl_component_create(cid, OHL_K_QPU, "qpu");
    for (int i = 0; i < 16; i++) {
        wire(cid, cpu, i, scr, i);          /* char data -> display */
        wire(cid, cpu, 19 + i, npu, i);     /* CPU -> NPU data */
        wire(cid, npu, i, cpu, 17 + i);     /* NPU -> CPU result */
        wire(cid, cpu, 39 + i, gpu, i);     /* CPU -> GPU data */
        wire(cid, gpu, i, cpu, 34 + i);     /* GPU -> CPU result */
        wire(cid, cpu, 59 + i, fpga, i);    /* CPU -> FPGA data */
        wire(cid, fpga, i, cpu, 51 + i);    /* FPGA -> CPU result */
        wire(cid, cpu, 79 + i, tsu, i);     /* CPU -> TSU data */
        wire(cid, tsu, i, cpu, 68 + i);     /* TSU -> CPU result */
        wire(cid, cpu, 99 + i, qpu, i);     /* CPU -> QPU data */
        wire(cid, qpu, i, cpu, 85 + i);     /* QPU -> CPU result */
    }
    wire(cid, cpu, 18, scr, 16);            /* char strobe */
    for (int s = 0; s < 4; s++) {
        wire(cid, cpu, 35 + s, npu, 16 + s);
        wire(cid, cpu, 55 + s, gpu, 16 + s);
        wire(cid, cpu, 75 + s, fpga, 16 + s);
        wire(cid, cpu, 95 + s, tsu, 16 + s);
        wire(cid, cpu, 115 + s, qpu, 16 + s);
    }
    wire(cid, npu, 16, cpu, 33);            /* NPU done */
    wire(cid, gpu, 16, cpu, 50);            /* GPU done */
    wire(cid, fpga, 16, cpu, 67);           /* FPGA done */
    wire(cid, tsu, 16, cpu, 84);            /* TSU done */
    wire(cid, qpu, 16, cpu, 101);           /* QPU done */
    (void)ohl_screen_attach(scr, cpu);
    return OHL_OK;
}

int ohl_demo_catalog_load(int cid, const char *id)
{
    if (!id) return OHL_ERR_ARG;
    if (ohl_circuit_count(cid) != 0) return OHL_ERR_STATE;
    if (strcmp(id, "half_adder") == 0)      return demo_half_adder(cid);
    if (strcmp(id, "xor_dff") == 0)         return demo_xor_dff(cid);
    if (strcmp(id, "fpga_lut4") == 0)       return demo_fpga_lut4(cid);
    if (strcmp(id, "fpga_fdce") == 0)       return demo_fpga_fdce(cid);
    if (strcmp(id, "fpga_toggle") == 0)     return demo_fpga_toggle(cid);
    if (strcmp(id, "fpga_counter2") == 0)   return demo_fpga_counter2(cid);
    if (strcmp(id, "fpga_fabric") == 0)     return demo_fpga_fabric(cid);
    if (strcmp(id, "full_adder") == 0)      return demo_full_adder(cid);
    if (strcmp(id, "adder8_nand") == 0)     return demo_adder8_nand(cid);
    if (strcmp(id, "adder8_compound") == 0) return demo_adder8_compound(cid);
    if (strcmp(id, "alu16") == 0)           return demo_alu16(cid);
    if (strcmp(id, "regfile_pc") == 0)      return demo_regfile_pc(cid);
    if (strcmp(id, "memory_system") == 0)   return demo_memory_system(cid);
    if (strcmp(id, "cpu16_program") == 0)   return demo_cpu16_program(cid);
    if (strcmp(id, "cpu16_xpus") == 0)      return demo_cpu16_xpus(cid);
    return OHL_ERR_ARG;
}
