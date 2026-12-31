#include "cpu16.h"

#include "alu.h"
#include "bus.h"
#include "compound_logic.h"
#include "memory.h"
#include "fpga_block.h"
#include "gpu4.h"
#include "npu4.h"
#include "qpu.h"
#include "tsu_pbits.h"
#include "tiny_accel.h"
#include "tiny_transformer.h"
#include "tiny_transformer_hw.h"
#include "os_disk_bytes.h"
#include "reg16.h"
#include "signal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CPU_DISK_WORDS OHL_DISK_WORDS
#define ROM_BASE 0xFF00u
#define OS_STRING_SLOT_WORDS 32
#define OS_CODE_BLOCK 12
#define OS_CODE_WORDS 384

typedef struct {
    Circuit *sub;
    Component *alu, *rf, *pc, *ir, *ram, *bus, *dec;

    uint16_t mar, mdr, ir_val;
    bool zero_flag, running, process_running, halted, trap_active;
    uint16_t out_char, in_char, in_pending;
    bool char_strobe;   /* true during the instruction cycle that printed out_char */
    uint16_t trap_handler[16];   /* 0 = built-in service, else guest handler PC */
    uint16_t ret_pc[16]; int ret_sp;
    uint16_t guest_bank[128];   /* saved upper RAM across user program execution */
    uint8_t  xpu_mask;          /* bit0 = NPU4 enabled, bit1 = GPU4 enabled */
    uint8_t  xpu_mode;          /* 0 = NPU4, 1 = GPU4 (guest-selected target) */
    uint16_t disk[CPU_DISK_WORDS];
    bool disk_loaded;

    char console[131072]; size_t console_len;
    char stdin_buf[8192]; size_t stdin_pos;
    uint64_t cycles, instructions;
    uint8_t last_opcode;
    uint16_t last_pc;
    TinyAccel *tiny;
} Cpu16State;

static Cpu16State *state_of(const Component *cpu);

static void cpu16_destroy(void *data)
{
    Cpu16State *st = (Cpu16State *)data;
    if (!st) return;
    tiny_accel_destroy(st->tiny);
    circuit_destroy(st->sub);
    free(st);
}

static void drive16(Component *c, uint32_t base, uint16_t v)
{
    for (int i = 0; i < 16; i++)
        component_set_in(c, base + (uint32_t)i, sig_from_bit((v >> i) & 1u));
}
static void drive2(Component *c, uint32_t base, uint16_t v)
{
    component_set_in(c, base, sig_from_bit(v & 1u));
    component_set_in(c, base + 1u, sig_from_bit((v >> 1) & 1u));
}
static void drive3(Component *c, uint32_t base, uint16_t v)
{
    for (int i = 0; i < 3; i++)
        component_set_in(c, base + (uint32_t)i, sig_from_bit((v >> i) & 1u));
}
static uint16_t out16(const Component *c, uint32_t base)
{
    uint16_t v = 0;
    for (int i = 0; i < 16; i++)
        if (sig_is_one(c->out[base + (uint32_t)i])) v |= (uint16_t)(1u << i);
    return v;
}
static void drive_out16(Component *c, uint32_t base, uint16_t v)
{
    for (int i = 0; i < 16; i++)
        c->out[base + (uint32_t)i] = sig_from_bit((v >> i) & 1u);
}

static void console_append_char(Cpu16State *st, char c)
{
    if (st->console_len + 2 >= sizeof(st->console)) return;
    st->console[st->console_len++] = c;
    st->console[st->console_len] = '\0';
    st->char_strobe = true;
}
static void console_append(Cpu16State *st, const char *s)
{
    size_t n = strlen(s);
    if (st->console_len + n >= sizeof(st->console) - 1) return;
    memcpy(st->console + st->console_len, s, n);
    st->console_len += n;
    st->console[st->console_len] = '\0';
}
static void console_printf(Cpu16State *st, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    console_append(st, tmp);
}

static int mem_read(Cpu16State *st, uint16_t addr, uint16_t *out)
{
    if (addr < OHL_RAM16_WORDS) return ram16_read_word(st->ram, addr, out);
    if (addr >= ROM_BASE && addr < ROM_BASE + 16u) {
        *out = st->trap_handler[(addr - ROM_BASE) / 2u];
        return 0;
    }
    *out = 0;
    return 0;
}
static int mem_write(Cpu16State *st, uint16_t addr, uint16_t v)
{
    if (addr >= OHL_RAM16_WORDS) return -1;
    return ram16_write_word(st->ram, addr, v);
}

/* Use the ALU16 subcomponent for one arithmetic/logic operation */
static uint16_t alu_eval(Cpu16State *st, uint16_t a, uint16_t b,
                         uint16_t op, uint16_t cin,
                         int *flag_z, int *flag_c, int *flag_n)
{
    drive16(st->alu, 0, a);
    drive16(st->alu, 16, b);
    drive3(st->alu, 32, op);
    component_set_in(st->alu, 35, sig_from_bit(cin ? 1 : 0));
    (void)circuit_settle(st->sub);
    uint16_t r = out16(st->alu, 0);
    if (flag_z) *flag_z = (st->alu->out[16] == SIG_1);
    if (flag_c) *flag_c = (st->alu->out[17] == SIG_1);
    if (flag_n) *flag_n = (st->alu->out[18] == SIG_1);
    return r;
}

static void rf_write(Cpu16State *st, int reg, uint16_t value)
{
    drive16(st->rf, 0, value);
    drive2(st->rf, 16, (uint16_t)reg); /* dst_sel */
    drive2(st->rf, 19, (uint16_t)reg); /* src_a_sel */
    drive2(st->rf, 21, (uint16_t)reg); /* src_b_sel */
    component_set_in(st->rf, 18, SIG_1); /* we */
    (void)circuit_step(st->sub);
    component_set_in(st->rf, 18, SIG_0);
}

static uint16_t rf_read(Cpu16State *st, int reg)
{
    drive2(st->rf, 19, (uint16_t)reg); /* src_a_sel */
    drive2(st->rf, 21, (uint16_t)reg); /* src_b_sel */
    component_set_in(st->rf, 23, SIG_1);
    component_set_in(st->rf, 24, SIG_1);
    (void)circuit_settle(st->sub);
    return out16(st->rf, 0);
}

static void pc_load(Cpu16State *st, uint16_t addr)
{
    drive16(st->pc, 0, addr);
    component_set_in(st->pc, 16, SIG_1);
    component_set_in(st->pc, 17, SIG_0);
    (void)circuit_step(st->sub);
    component_set_in(st->pc, 16, SIG_0);
}

/* Forward declaration of instruction executor */
static int exec_instruction(Component *owner);

/* Stage 4 BIOS: device primitives invoked by the guest OS assembly on disk. */
static void bios_put_char(Cpu16State *st, char c)
{
    st->out_char = (uint16_t)(unsigned char)c;
    console_append_char(st, c);
}

static void bios_put_hex(Cpu16State *st, uint16_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char s[5] = { hex[(v >> 12) & 0xFu], hex[(v >> 8) & 0xFu],
                  hex[(v >> 4) & 0xFu],  hex[v & 0xFu], '\0' };
    console_append(st, s);
}

static void bios_run_child(Component *owner, Cpu16State *st)
{
    uint16_t saved_pc = (uint16_t)pc16_value(st->pc);
    bool saved_proc = st->process_running;
    pc_load(st, 128);
    st->process_running = true;
    int guard = 0;
    while (st->running && st->process_running && guard++ < 100000)
        (void)exec_instruction(owner);
    /* Restore guest OS code that lived in RAM 128..255 */
    for (uint16_t i = 0; i < 128; i++)
        (void)ram16_write_word(st->ram, (uint16_t)(128 + i), st->guest_bank[i]);
    pc_load(st, saved_pc);
    st->process_running = saved_proc;
}

/* Drive an external XPU sibling (0=NPU4, 1=GPU4, 2=FPGA, 3=TSU, 4=QPU) over
 * its dedicated CPU XPU bus, keeping visible wires live. */
static Component *find_xpu(Component *owner, Cpu16State *st, int target)
{
    Circuit *c = (Circuit *)(owner ? owner->owner : NULL);
    if (!c || target < 0 || target > 4) return NULL;
    if (!(st->xpu_mask & (1u << target))) return NULL;
    const char *kinds[5] = { "NPU4", "GPU4", "FPGA", "TSU", "QPU" };
    for (size_t i = 0; i < c->n_comps; i++)
        if (strcmp(c->comps[i]->kind, kinds[target]) == 0) return c->comps[i];
    return NULL;
}

static void xpu_bus_io(Component *owner, Component *xpu, int to_xpu)
{
    Circuit *c = (Circuit *)owner->owner;
    if (!c) return;
    for (size_t i = 0; i < c->n_wires; i++) {
        Wire *w = &c->wires[i];
        if (to_xpu && w->src == owner && w->dst == xpu)
            xpu->in[w->dst_port] = owner->out[w->src_port];
        else if (!to_xpu && w->src == xpu && w->dst == owner)
            owner->in[w->dst_port] = xpu->out[w->src_port];
    }
}

/* op: 0=load_w, 1=load_a, 2=exec, 3=read_row */
static void cpu_xpu_command(Component *owner, Cpu16State *st, int target,
                            int op, uint16_t data)
{
    Component *xpu = find_xpu(owner, st, target);
    if (!xpu) { if (op == 3) rf_write(st, 0, 0); return; }
    static const uint32_t dbus_t[5] = { 19u, 39u, 59u, 79u, 99u };
    static const uint32_t sbus_t[5] = { 35u, 55u, 75u, 95u, 115u };
    static const uint32_t rbus_t[5] = { 17u, 34u, 51u, 68u, 85u };
    static const uint32_t dport_t[5] = { 33u, 50u, 67u, 84u, 101u };
    uint32_t dbus = dbus_t[target], sbus = sbus_t[target];
    uint32_t rbus = rbus_t[target], dport = dport_t[target];
    drive_out16(owner, dbus, data);
    owner->out[sbus + (uint32_t)op] = SIG_1;
    xpu_bus_io(owner, xpu, 1);
    if (target == 1) {
        if (op == 0) gpu4_load_w(xpu, data);
        else if (op == 1) gpu4_load_a(xpu, data);
        else if (op == 2) gpu4_exec(xpu);
        else gpu4_read(xpu, (int)(data & 3u));
    } else if (target == 2) {
        if (op == 0) fpga_block_load_w(xpu, data);
        else if (op == 1) fpga_block_load_a(xpu, data);
        else if (op == 2) fpga_block_exec(xpu, data);
        else fpga_block_read(xpu, data);
    } else if (target == 3) {
        if (op == 0) tsu_load_w(xpu, data);
        else if (op == 1) tsu_load_a(xpu, data);
        else if (op == 2) tsu_exec(xpu);
        else tsu_read(xpu, (int)(data & 0xFFu));
    } else if (target == 4) {
        if (op == 0) qpu_load_w(xpu, data);
        else if (op == 1) qpu_load_a(xpu, data);
        else if (op == 2) qpu_exec(xpu);
        else qpu_read(xpu, (int)(data & 0xFFu));
    } else {
        if (op == 0) npu4_load_w(xpu, data);
        else if (op == 1) npu4_load_a(xpu, data);
        else if (op == 2) npu4_exec(xpu);
        else npu4_read(xpu, (int)(data & 3u));
    }
    owner->out[sbus + (uint32_t)op] = SIG_0;
    xpu_bus_io(owner, xpu, 0);
    uint16_t res = 0;
    for (int i = 0; i < 16; i++)
        if (owner->in[rbus + (uint32_t)i] == SIG_1) res |= (uint16_t)(1u << i);
    int done = target == 1 ? gpu4_done(xpu)
             : target == 2 ? fpga_block_done(xpu)
             : target == 3 ? tsu_done(xpu)
             : target == 4 ? qpu_done(xpu) : npu4_done(xpu);
    owner->in[dport] = done ? SIG_1 : SIG_0;
    if (op == 3) rf_write(st, 0, res);
}

static void bios_put_str(Cpu16State *st, int id)
{
    int base = 4 * OHL_DISK_BLOCK_WORDS + id * OS_STRING_SLOT_WORDS;
    if (!st->disk_loaded || id < 0 || id > 31) return;
    for (int slot = 0; slot < OS_STRING_SLOT_WORDS; slot++) {
        uint16_t w = st->disk[base + slot];
        char hi = (char)(w >> 8), lo = (char)(w & 0xFF);
        if (!hi && !lo) break;
        bios_put_char(st, hi);
        if (!lo) break;
        bios_put_char(st, lo);
    }
}

static void cpu_exec_trap(Component *owner, Cpu16State *st, uint8_t code)
{
    uint16_t handler = (code < 16) ? st->trap_handler[code] : 0;
    if (handler != 0) {
        /* Jump to guest trap handler via TRAP vector table */
        if (st->ret_sp < 16) st->ret_pc[st->ret_sp++] = (uint16_t)pc16_value(st->pc);
        st->trap_active = true;
        pc_load(st, handler);
        return;
    }
    switch (code) {
    case 0: /* POWER_OFF / child exit */
        if (st->process_running) {
            st->process_running = false;
            st->trap_active = false;
            if (st->ret_sp > 0) pc_load(st, st->ret_pc[--st->ret_sp]);
        } else {
            st->running = false;
            st->halted = true;
        }
        break;
    case 1: /* legacy PRINT_CHAR (TXT program) */
    case 8: /* BIOS PUT_CHAR: R0 -> display */
        bios_put_char(st, (char)(rf_read(st, 0) & 0xFFu));
        break;
    case 2: /* legacy READ_CHAR line */
    case 9: { /* BIOS GET_CHAR: keyboard -> R0 */
        uint16_t ch = 0;
        if (st->stdin_pos < strlen(st->stdin_buf))
            ch = (unsigned char)st->stdin_buf[st->stdin_pos++];
        else if (st->in_pending) {
            ch = st->in_char;
            st->in_pending = 0;
        }
        /* Case-sensitive input: commands must be typed in lowercase */
        rf_write(st, 0, ch);
        break;
    }
    case 3: /* BIOS RET: pop guest CALL return address */
        if (st->ret_sp > 0) pc_load(st, st->ret_pc[--st->ret_sp]);
        else { st->running = false; st->halted = true; }
        break;
    case 7: { /* BIOS LOAD_GUEST_OS: disk blocks 12..13 -> RAM 0..255 */
        if (st->disk_loaded) {
            uint16_t entry = st->disk[127]; /* guest SHELL offset */
            int base = OS_CODE_BLOCK * OHL_DISK_BLOCK_WORDS;
            for (uint16_t i = 0; i < OS_CODE_WORDS; i++)
                (void)ram16_write_word(st->ram, i, st->disk[base + i]);
            pc_load(st, entry);
        }
        break;
    }
    case 15: /* BIOS CALL: push return PC, jump to address in R0 */
        if (st->ret_sp < 16) st->ret_pc[st->ret_sp++] = (uint16_t)pc16_value(st->pc);
        pc_load(st, rf_read(st, 0));
        break;
    case 10: { /* BIOS PUT_STR: R1 = string id, text streamed from disk block 4 */
        int base = 4 * OHL_DISK_BLOCK_WORDS +
                   (int)(rf_read(st, 1) & 0xFFu) * OS_STRING_SLOT_WORDS;
        for (int slot = 0; slot < OS_STRING_SLOT_WORDS; slot++) {
            uint16_t w = st->disk[base + slot];
            char hi = (char)(w >> 8), lo = (char)(w & 0xFF);
            if (!hi && !lo) break;
            bios_put_char(st, hi);
            if (!lo) break;
            bios_put_char(st, lo);
        }
        break;
    }
    case 11: { /* BIOS DISK_READ: R1=block, R2=offset -> R0 */
        uint16_t blk = rf_read(st, 1) & 0x0Fu, off = rf_read(st, 2) & 0x7Fu;
        rf_write(st, 0, st->disk[blk * OHL_DISK_BLOCK_WORDS + off]);
        break;
    }
    case 12: { /* BIOS EXEC_FILE: load R3=file idx into RAM 128..255, run child, restore guest OS */
        int entry = 129 + 4 * (int)(rf_read(st, 3) & 0x03u);
        uint16_t block = st->disk[entry + 2], size = st->disk[entry + 3];
        for (uint16_t i = 0; i < 128; i++)
            (void)ram16_read_word(st->ram, (uint16_t)(128 + i), &st->guest_bank[i]);
        for (int i = 0; i < 128; i++) (void)mem_write(st, (uint16_t)(128 + i), 0);
        if (size <= 128)
            for (int i = 0; i < size; i++)
                (void)mem_write(st, (uint16_t)(128 + i),
                                st->disk[block * OHL_DISK_BLOCK_WORDS + (uint16_t)i]);
        rf_write(st, 0, size);
        bios_run_child(owner, st);
        break;
    }
    case 13: /* BIOS RUN_CHILD (legacy) */
        bios_run_child(owner, st);
        break;
    case 14: /* BIOS PUT_HEX: R0 -> 4 hex digits */
        bios_put_hex(st, rf_read(st, 0));
        break;
    case 16: /* BIOS PUT_DEC: R0 -> unsigned decimal */
        console_printf(st, "%u", (unsigned)rf_read(st, 0));
        break;
    case 17: { /* BIOS PUT_WORD_CHARS: packed 2 ASCII chars in R0 */
        uint16_t w = rf_read(st, 0);
        bios_put_char(st, (char)(w >> 8));
        if ((char)(w & 0xFF) != ' ') bios_put_char(st, (char)(w & 0xFF));
        break;
    }
    case 18: /* BIOS XPU_LOAD_W: R1=block, R2=offset, target from xpu_mode */
    case 19: { /* BIOS XPU_LOAD_A */
        int target = st->xpu_mode & 7u;
        uint32_t idx = ((uint32_t)(rf_read(st, 1) & 0x0Fu) * OHL_DISK_BLOCK_WORDS) +
                       (uint32_t)(rf_read(st, 2) & 0x7Fu);
        if (st->disk_loaded && idx < CPU_DISK_WORDS)
            cpu_xpu_command(owner, st, target, (int)(code - 18), st->disk[idx]);
        break;
    }
    case 20: /* BIOS XPU_EXEC: R1 = 0 ok, 1 device missing/disabled */
        {
            int target = st->xpu_mode & 7u;
            cpu_xpu_command(owner, st, target, 2, rf_read(st, 2));
            if (!find_xpu(owner, st, target))
                bios_put_str(st, target == 1 ? 29 : 27);
            rf_write(st, 1, find_xpu(owner, st, target) ? 0u : 1u);
        }
        break;
    case 21: { /* BIOS XPU_READ: R3 = row/addr -> result in R0 */
        uint16_t row = rf_read(st, 3);
        cpu_xpu_command(owner, st, st->xpu_mode & 7u, 3,
                        (st->xpu_mode >= 2) ? (row & 0xFFu) : (row & 3u));
        break;
    }
    case 22: { /* BIOS PUT_XPU_ROW: print 4 signed INT4 nibbles of R0 */
        uint16_t w = rf_read(st, 0);
        for (int k = 0; k < 4; k++) {
            int v = (int)((w >> (k * 4)) & 0xFu);
            if (v >= 8) v -= 16;
            if (k) console_append_char(st, ' ');
            console_printf(st, "%d", v);
        }
        console_append_char(st, '\n');
        break;
    }
    case 27: /* BIOS XPU_SET_MODE: R0 = 0 NPU4, 1 GPU4, 2 FPGA, 3 TSU, 4 QPU */
        st->xpu_mode = (uint8_t)(rf_read(st, 0) & 7u);
        break;
    case 28: { /* BIOS FPGA_RUN: exec programmed FPGA with R2 data, print result */
        Component *fpga = find_xpu(owner, st, 2);
        if (!fpga) {
            console_append(st, "FPGA not present\n");
            rf_write(st, 0, 0);
            rf_write(st, 1, 1);
            break;
        }
        cpu_xpu_command(owner, st, 2, 2, rf_read(st, 2));
        uint16_t val = fpga_block_result(fpga);
        rf_write(st, 0, val);
        rf_write(st, 1, 0);
        console_printf(st, "FPGA result: %u\n", (unsigned)val);
        break;
    }
    case 29: /* BIOS TINY_ACCEL_RUN: demo with screen output */
        if (cpu16_tiny_demo(owner) == 0) {
            rf_write(st, 1, 0);
        } else {
            console_append(st, "TINY ACCEL ERROR\n");
            rf_write(st, 1, 1);
        }
        break;
    case 30: /* BIOS PUT_XPU_HEADER: disk string 26 (NPU) or 28 (GPU) */
        bios_put_str(st, (st->xpu_mode & 3u) == 1 ? 28 : 26);
        break;
    default:
        console_printf(st, "\n[BIOS ERROR]: Unknown trap code %d\n", code);
        st->running = false;
        st->halted = true;
        break;
    }
}

/* Append typed input to the guest OS shell stream and resume a halted shell */
int cpu16_feed_stdin(Component *cpu, const char *text)
{
    Cpu16State *st = state_of(cpu);
    if (!st || !text) return -1;
    size_t add = strlen(text);
    if (st->stdin_pos + add + 2 >= sizeof(st->stdin_buf)) return -1;
    memcpy(st->stdin_buf + st->stdin_pos, text, add + 1);
    if (!st->running && st->halted) {
        st->running = true;
        st->halted = false;
        /* Re-enter the guest shell (boot sector word 127 holds its address) */
        pc_load(st, st->disk_loaded ? st->disk[127] : 0);
    }
    return 0;
}

/* Sequential microcoded MUL / DIV using ALU16 */
static uint16_t micro_mul(Cpu16State *st, uint16_t a, uint16_t b, uint64_t *extra_cycles)
{
    uint16_t acc = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1u) {
            int z, c, n;
            acc = alu_eval(st, acc, a, 0, 0, &z, &c, &n);
            (*extra_cycles)++;
        }
        a = (uint16_t)(a << 1);
        b = (uint16_t)(b >> 1);
    }
    return acc;
}
static uint16_t micro_div(Cpu16State *st, uint16_t a, uint16_t b, uint64_t *extra_cycles)
{
    if (b == 0) return a;
    uint16_t quot = 0, rem = 0;
    for (int i = 15; i >= 0; i--) {
        rem = (uint16_t)((rem << 1) | ((a >> i) & 1u));
        int z = 0, c = 0, n = 0;
        uint16_t diff = alu_eval(st, rem, b, 1, 0, &z, &c, &n);
        (*extra_cycles)++;
        if (c) { rem = diff; quot |= (uint16_t)(1u << i); }
    }
    return quot;
}

/* Execute one full FETCH -> DECODE -> EXEC instruction */
static int exec_instruction(Component *owner)
{
    Cpu16State *st = (Cpu16State *)owner->data;
    if (!st || !st->running) return 1;
    st->char_strobe = false;

    /* FETCH: MAR <- PC; IR <- MEM[MAR]; PC <- PC + 1 */
    st->mar = (uint16_t)pc16_value(st->pc);
    (void)mem_read(st, st->mar, &st->mdr);
    drive16(st->ir, 0, st->mdr);
    component_set_in(st->ir, 16, SIG_1);
    component_set_in(st->pc, 16, SIG_0);
    component_set_in(st->pc, 17, SIG_1); /* PC <- PC + 1 */
    (void)circuit_step(st->sub); /* clocks IR and PC simultaneously */
    component_set_in(st->ir, 16, SIG_0);
    component_set_in(st->pc, 17, SIG_0);
    st->ir_val = st->mdr;
    st->last_pc = st->mar;

    /* DECODE */
    uint8_t opcode = (uint8_t)((st->ir_val >> 12) & 0x0Fu);
    uint8_t reg    = (uint8_t)((st->ir_val >> 8) & 0x03u);
    uint16_t val   = st->ir_val & 0xFFu;
    st->last_opcode = opcode;
    st->cycles += 3;
    st->instructions++;

    /* EXEC */
    uint64_t extra = 0;
    switch (opcode) {
    case 0: /* HALT */
        if (st->process_running) {
            st->process_running = false;
            st->trap_active = false;
            if (st->ret_sp > 0) pc_load(st, st->ret_pc[--st->ret_sp]);
        } else {
            st->running = false; st->halted = true;
        }
        break;
    case 1: /* LOAD */
        rf_write(st, reg, val);
        break;
    case 2: /* PRINT */
        console_printf(st, "R%d = %d\n", reg, (int)rf_read(st, reg));
        st->out_char = (uint16_t)(rf_read(st, reg) & 0xFFu);
        break;
    case 3: /* ADD */
    case 4: /* SUB */
    case 5: /* CMP */
    {
        int z = 0, c = 0, n = 0;
        uint16_t a = rf_read(st, reg);
        uint16_t r = alu_eval(st, a, val, (opcode == 4 || opcode == 5) ? 1 : 0,
                              0, &z, &c, &n);
        if (opcode == 5) st->zero_flag = (a == val);
        else rf_write(st, reg, r);
        break;
    }
    case 6: /* JZ */
        if (st->zero_flag) pc_load(st, val);
        break;
    case 7: /* JMP */
        pc_load(st, val);
        break;
    case 8: /* TRAP */
        cpu_exec_trap(owner, st, (uint8_t)val);
        break;
    case 9: /* MUL */
        rf_write(st, reg, micro_mul(st, rf_read(st, reg), val, &extra));
        break;
    case 10: /* DIV */
        rf_write(st, reg, micro_div(st, rf_read(st, reg), val, &extra));
        break;
    default:
        console_printf(st, "Unknown opcode: %d\n", opcode);
        st->running = false; st->halted = true;
        break;
    }
    st->cycles += extra;

    /* Writeback phase: expose status on output ports */
    drive_out16(owner, 0, st->out_char);
    owner->out[16] = sig_from_bit(st->halted ? 1 : 0);
    owner->out[17] = sig_from_bit(st->trap_active ? 1 : 0);
    owner->out[18] = sig_from_bit(st->char_strobe ? 1 : 0);
    return st->halted ? 1 : 0;
}

static void cpu16_clock(Component *c)
{
    (void)exec_instruction(c);
}

static Component *add_sub(Circuit *sub, Component *child)
{
    if (!circuit_add(sub, child)) abort();
    return child;
}

Component *cpu16_create(const char *name)
{
    Cpu16State *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->running = true;
    st->tiny = tiny_accel_create();
    if (!st->tiny) abort();

    Circuit *sub = circuit_create();
    st->sub = sub;
    st->alu = add_sub(sub, alu16_create("cpu_alu"));
    st->rf  = add_sub(sub, regfile4x16_create("cpu_rf"));
    st->pc  = add_sub(sub, pc16_create("cpu_pc"));
    st->ir  = add_sub(sub, ir16_create("cpu_ir"));
    st->ram = add_sub(sub, ram16_create("cpu_ram"));
    st->bus = add_sub(sub, bus16_create("cpu_bus", 2));
    st->dec = add_sub(sub, addr_decoder16_create("cpu_dec"));

    /* Connect datapath: RAM[15:0] -> BUS driver 0, IR immediate -> decoder */
    for (int i = 0; i < 16; i++)
        if (circuit_connect(sub, st->ram, (uint32_t)i, st->bus, (uint32_t)i) != 0) abort();
    for (int i = 0; i < 8; i++)
        if (circuit_connect(sub, st->ir, (uint32_t)i, st->dec, (uint32_t)i) != 0) abort();
    if (circuit_schedule(sub) != 0) abort();

    Component *c = component_create(name, "CPU16", 102, 119,
                                    NULL, cpu16_clock, st, cpu16_destroy);
    if (!c) abort();
    drive_out16(c, 0, 0);
    c->out[16] = SIG_0;
    c->out[17] = SIG_0;
    c->out[18] = SIG_0;
    drive_out16(c, 19, 0);
    c->out[35] = SIG_0;
    c->out[36] = SIG_0;
    c->out[37] = SIG_0;
    c->out[38] = SIG_0;
    drive_out16(c, 39, 0);
    c->out[55] = SIG_0;
    c->out[56] = SIG_0;
    c->out[57] = SIG_0;
    c->out[58] = SIG_0;
    drive_out16(c, 59, 0);
    c->out[75] = SIG_0;
    c->out[76] = SIG_0;
    c->out[77] = SIG_0;
    c->out[78] = SIG_0;
    drive_out16(c, 79, 0);
    c->out[95] = SIG_0;
    c->out[96] = SIG_0;
    c->out[97] = SIG_0;
    c->out[98] = SIG_0;
    drive_out16(c, 99, 0);
    c->out[115] = SIG_0;
    c->out[116] = SIG_0;
    c->out[117] = SIG_0;
    c->out[118] = SIG_0;
    st->xpu_mask = 31;
    return c;
}

static Cpu16State *state_of(const Component *cpu)
{
    return cpu && strcmp(cpu->kind, "CPU16") == 0 ? (Cpu16State *)cpu->data : NULL;
}

Circuit *cpu16_subcircuit(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? st->sub : NULL;
}

int cpu16_load_disk(Component *cpu, const char *disk_filename)
{
    Cpu16State *st = state_of(cpu);
    if (!st || !disk_filename) return -1;
    FILE *f = fopen(disk_filename, "rb");
    if (!f) return -1;
    size_t got = fread(st->disk, sizeof(uint16_t), CPU_DISK_WORDS, f);
    fclose(f);
    if (got != CPU_DISK_WORDS) return -1;
    st->disk_loaded = true;
    /* Boot sector -> RAM 0..127, FS directory -> RAM 128..140 */
    for (int i = 0; i < 128; i++)
        if (ram16_write_word(st->ram, (uint16_t)i, st->disk[i]) != 0) return -1;
    for (int i = 0; i < 13; i++)
        if (ram16_write_word(st->ram, (uint16_t)(128 + i), st->disk[128 + i]) != 0) return -1;
    return 0;
}

static int disk_install(Cpu16State *st)
{
    st->disk_loaded = true;
    for (int i = 0; i < 128; i++)
        if (ram16_write_word(st->ram, (uint16_t)i, st->disk[i]) != 0) return -1;
    for (int i = 0; i < 13; i++)
        if (ram16_write_word(st->ram, (uint16_t)(128 + i), st->disk[128 + i]) != 0) return -1;
    return 0;
}

int cpu16_load_disk_bytes(Component *cpu, const uint8_t *bytes, size_t len)
{
    Cpu16State *st = state_of(cpu);
    if (!st || !bytes || len != CPU_DISK_WORDS * 2u) return -1;
    for (size_t i = 0; i < CPU_DISK_WORDS; i++)
        st->disk[i] = (uint16_t)((uint16_t)bytes[i * 2u] |
                                 ((uint16_t)bytes[i * 2u + 1u] << 8));
    return disk_install(st);
}

int cpu16_boot_embedded(Component *cpu)
{
    return cpu16_load_disk_bytes(cpu, OHL_OS_DISK_BYTES, sizeof(OHL_OS_DISK_BYTES));
}

/* Cold boot: reset the CPU state and load the embedded OS disk image. */
int cpu16_power_on(Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    if (!st) return -1;
    st->running = true;
    st->halted = false;
    st->process_running = false;
    st->trap_active = false;
    st->zero_flag = false;
    st->char_strobe = false;
    st->mar = 0; st->mdr = 0; st->ir_val = 0;
    st->out_char = 0; st->in_char = 0; st->in_pending = 0;
    st->ret_sp = 0;
    st->console[0] = '\0'; st->console_len = 0;
    st->stdin_buf[0] = '\0'; st->stdin_pos = 0;
    st->cycles = 0; st->instructions = 0;
    st->last_opcode = 0; st->last_pc = 0;
    tiny_accel_clear(st->tiny);
    for (int r = 0; r < 4; r++) (void)regfile4x16_force(st->rf, r, 0);
    pc16_force(st->pc, 0);
    drive_out16(cpu, 0, 0);
    cpu->out[16] = SIG_0;
    cpu->out[17] = SIG_0;
    cpu->out[18] = SIG_0;
    drive_out16(cpu, 19, 0);
    cpu->out[35] = SIG_0;
    cpu->out[36] = SIG_0;
    cpu->out[37] = SIG_0;
    cpu->out[38] = SIG_0;
    drive_out16(cpu, 39, 0);
    cpu->out[55] = SIG_0;
    cpu->out[56] = SIG_0;
    cpu->out[57] = SIG_0;
    cpu->out[58] = SIG_0;
    drive_out16(cpu, 59, 0);
    cpu->out[75] = SIG_0;
    cpu->out[76] = SIG_0;
    cpu->out[77] = SIG_0;
    cpu->out[78] = SIG_0;
    drive_out16(cpu, 79, 0);
    cpu->out[95] = SIG_0;
    cpu->out[96] = SIG_0;
    cpu->out[97] = SIG_0;
    cpu->out[98] = SIG_0;
    drive_out16(cpu, 99, 0);
    cpu->out[115] = SIG_0;
    cpu->out[116] = SIG_0;
    cpu->out[117] = SIG_0;
    cpu->out[118] = SIG_0;
    return cpu16_boot_embedded(cpu);
}

int cpu16_set_xpu_mask(Component *cpu, uint8_t mask)
{
    Cpu16State *st = state_of(cpu);
    if (!st) return -1;
    st->xpu_mask = mask & 31u;
    return 0;
}

int cpu16_disk_word(const Component *cpu, uint16_t index, uint16_t *out)
{
    Cpu16State *st = state_of(cpu);
    if (!st || !out || !st->disk_loaded || index >= CPU_DISK_WORDS) return -1;
    *out = st->disk[index];
    return 0;
}

int cpu16_write_mem(Component *cpu, uint16_t addr, uint16_t value)
{
    Cpu16State *st = state_of(cpu);
    return st ? mem_write(st, addr, value) : -1;
}

int cpu16_read_mem(const Component *cpu, uint16_t addr, uint16_t *out)
{
    Cpu16State *st = state_of(cpu);
    return (st && out) ? mem_read(st, addr, out) : -1;
}

int cpu16_set_reg(Component *cpu, int reg, uint16_t value)
{
    Cpu16State *st = state_of(cpu);
    if (!st || reg < 0 || reg > 3) return -1;
    rf_write(st, reg, value);
    return 0;
}

uint16_t cpu16_get_reg(const Component *cpu, int reg)
{
    Cpu16State *st = state_of(cpu);
    return (st && reg >= 0 && reg <= 3) ? rf_read(st, reg) : 0;
}

uint16_t cpu16_get_pc(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? (uint16_t)pc16_value(st->pc) : 0;
}

int cpu16_halted(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? st->halted : 1;
}

int cpu16_zero_flag(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? st->zero_flag : 0;
}

uint16_t cpu16_out_char(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? st->out_char : 0;
}

void cpu16_set_in_char(Component *cpu, uint16_t ch)
{
    Cpu16State *st = state_of(cpu);
    if (st) { st->in_char = ch; st->in_pending = 1; }
}

void cpu16_set_stdin(Component *cpu, const char *text)
{
    Cpu16State *st = state_of(cpu);
    if (!st || !text) return;
    size_t n = strlen(text);
    if (n >= sizeof(st->stdin_buf)) n = sizeof(st->stdin_buf) - 1;
    memcpy(st->stdin_buf, text, n);
    st->stdin_buf[n] = '\0';
    st->stdin_pos = 0;
}

int cpu16_console(const Component *cpu, char *buf, int cap)
{
    Cpu16State *st = state_of(cpu);
    if (!st || !buf || cap <= 0) return -1;
    int n = (int)st->console_len;
    if (n >= cap) n = cap - 1;
    memcpy(buf, st->console, (size_t)n);
    buf[n] = '\0';
    return n;
}

int cpu16_set_trap_handler(Component *cpu, int code, uint16_t addr)
{
    Cpu16State *st = state_of(cpu);
    if (!st || code < 0 || code > 7) return -1;
    st->trap_handler[code] = addr;
    return 0;
}

uint64_t cpu16_cycles(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? st->cycles : 0;
}

uint64_t cpu16_instructions(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? st->instructions : 0;
}

uint8_t cpu16_last_opcode(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st ? st->last_opcode : 0;
}

int cpu16_step_instruction(Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    if (!st) return -1;
    if (!st->running) return 1;
    return exec_instruction(cpu);
}

int cpu16_run(Component *cpu, int max_instructions, FILE *console)
{
    Cpu16State *st = state_of(cpu);
    if (!st) return -1;
    int n = 0;
    while (st->running && (max_instructions < 0 || n < max_instructions)) {
        (void)exec_instruction(cpu);
        n++;
    }
    if (console) fwrite(st->console, 1, st->console_len, console);
    return n;
}

int cpu16_tiny_set_desc(Component *cpu, const TinyAccelDesc *desc)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny ? tiny_accel_set_desc(st->tiny, desc) : -1;
}

int cpu16_tiny_run_desc(Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny ? tiny_accel_run_desc(st->tiny) : -1;
}

int cpu16_tiny_status(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny ? tiny_accel_status(st->tiny) : TINY_ACCEL_STATUS_ERROR;
}

const TinyAccelStats *cpu16_tiny_stats(const Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny ? tiny_accel_stats(st->tiny) : NULL;
}

int cpu16_tiny_sram_write(Component *cpu, uint16_t addr, uint16_t word)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny ? tiny_accel_sram_write_word(st->tiny, addr, word) : -1;
}

int cpu16_tiny_sram_read(const Component *cpu, uint16_t addr, uint16_t *out)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny ? tiny_accel_sram_read_word(st->tiny, addr, out) : -1;
}

int cpu16_tiny_dma(Component *cpu, uint16_t dst_addr, const uint16_t *src,
                   int words)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny
             ? tiny_accel_dma_load(st->tiny, dst_addr, src, words) : -1;
}

int cpu16_tiny_dma_disk(Component *cpu, uint16_t dst_addr,
                        uint16_t disk_index, int words)
{
    Cpu16State *st = state_of(cpu);
    return st && st->tiny && st->disk_loaded
             ? tiny_accel_dma_disk_load(st->tiny, dst_addr, st->disk,
                                        disk_index, words) : -1;
}

int cpu16_tiny_demo(Component *cpu)
{
    Cpu16State *st = state_of(cpu);
    if (!st || !st->tiny) return -1;
    int8_t out[TINY_ACCEL_DEMO_OUT];
    TinyAccelStats stats;
    if (tiny_accel_demo_run(st->tiny, out, &stats) != 0) return -1;
    console_printf(st,
        "TINY ACCEL OK: SRAM 4x512 DMA %ldw/%ldc GEMM %ldc FUSE %ldc CYC %ld\n",
        stats.dma_words, stats.dma_cycles, stats.gemm_cycles,
        stats.fusion_cycles, stats.total_cycles);
    console_printf(st, "OUT: %d %d %d %d\n",
        (int)out[0], (int)out[1], (int)out[2], (int)out[3]);

    static const int tokens[TINY_SEQ] = { 1, 5, 3, 7, 2, 0, 4, 6 };
    TinyModel model;
    int32_t logits[TINY_SEQ][TINY_VOCAB];
    TinyTokenTrace tr;
    TinyTransformerHwStats hs;
    memset(&tr, 0, sizeof(tr));
    tiny_model_init(&model, 0x13579BDFu);
    if (tiny_transformer_hw_prefill(&model, tokens, TINY_SEQ, logits, &tr,
                                    &hs) != 0) {
        console_append(st, "TINY LAYER ERROR\n");
        return -1;
    }
    console_printf(st,
        "TINY LAYER OK: L%d S%d DMA %ldc GEMM %ldc FUSE %ldc CYC %ld\n",
        hs.layers, hs.seq, hs.dma_cycles, hs.gemm_cycles,
        hs.fusion_cycles, hs.total_cycles);
    console_printf(st, "L0 OUT: %d %d %d %d\n",
        (int)tr.layer[0].out[0], (int)tr.layer[0].out[1],
        (int)tr.layer[0].out[2], (int)tr.layer[0].out[3]);
    console_printf(st, "L1 OUT: %d %d %d %d\n",
        (int)tr.layer[1].out[0], (int)tr.layer[1].out[1],
        (int)tr.layer[1].out[2], (int)tr.layer[1].out[3]);
    int bv = 0;
    for (int v = 1; v < TINY_VOCAB; v++)
        if (logits[TINY_SEQ - 1][v] > logits[TINY_SEQ - 1][bv]) bv = v;
    console_printf(st, "ARGMAX: %d %d\n", bv, (int)logits[TINY_SEQ - 1][bv]);
    return 0;
}
