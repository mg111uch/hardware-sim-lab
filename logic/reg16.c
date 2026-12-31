#include "reg16.h"
#include "compound.h"
#include "gates.h"
#include "signal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint16_t q;
    uint32_t width;
} RegState;

static void reg_destroy(void *data) { free(data); }

static RegState *reg_state_new(void)
{
    RegState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    return st;
}

static uint16_t read_word(const Component *c, uint32_t base)
{
    uint16_t v = 0;
    for (int i = 0; i < 16; i++)
        if (sig_is_one(c->in[base + (uint32_t)i])) v |= (uint16_t)(1u << i);
    return v;
}

static void drive_out(Component *c, uint16_t v)
{
    for (int i = 0; i < 16; i++)
        c->out[i] = sig_from_bit((v >> i) & 1u);
}

static void reg16_clock(Component *c)
{
    RegState *st = (RegState *)c->data;
    if (sig_is_one(c->in[16])) st->q = read_word(c, 0);
    drive_out(c, st->q);
}

Component *reg16_create(const char *name)
{
    Component *c = component_create(name, "REG16", 17, 16, NULL, reg16_clock,
                                    reg_state_new(), reg_destroy);
    if (!c) abort();
    return c;
}

Component *ir16_create(const char *name)
{
    Component *c = component_create(name, "IR16", 17, 16, NULL, reg16_clock,
                                    reg_state_new(), reg_destroy);
    if (!c) abort();
    return c;
}

void reg16_force(Component *reg, uint16_t value)
{
    if (!reg || !reg->data) return;
    ((RegState *)reg->data)->q = value;
    drive_out(reg, value);
}

uint16_t reg16_value(const Component *reg)
{
    return reg && reg->data ? ((RegState *)reg->data)->q : 0;
}

static void pc16_clock(Component *c)
{
    RegState *st = (RegState *)c->data;
    if (sig_is_one(c->in[16])) st->q = read_word(c, 0);
    else if (sig_is_one(c->in[17])) st->q = (uint16_t)(st->q + 1u);
    drive_out(c, st->q);
}

Component *pc16_create(const char *name)
{
    Component *c = component_create(name, "PC16", 18, 16, NULL, pc16_clock,
                                    reg_state_new(), reg_destroy);
    if (!c) abort();
    return c;
}

void pc16_force(Component *pc, uint16_t value)
{
    if (!pc || !pc->data) return;
    ((RegState *)pc->data)->q = value;
    drive_out(pc, value);
}

uint16_t pc16_value(const Component *pc)
{
    return pc && pc->data ? ((RegState *)pc->data)->q : 0;
}

/* ---- 4x16 register file as a sequential compound component ---- */

static Component *g(Circuit *sub, const char *prefix, int idx, GateKind k)
{
    char buf[80];
    snprintf(buf, sizeof(buf), "%s_%d", prefix, idx);
    Component *c = gate_create(circuit_strdup(sub, buf), k);
    if (!circuit_add(sub, c)) abort();
    return c;
}
static void w(Circuit *sub, Component *src, uint32_t sp,
              Component *dst, uint32_t dp)
{
    if (circuit_connect(sub, src, sp, dst, dp) != 0) abort();
}
static Component *outp(Circuit *sub, const char *name,
                       Component *src, uint32_t sp)
{
    Component *b = gate_create(circuit_strdup(sub, name), G_BUF);
    if (!circuit_add(sub, b)) abort();
    w(sub, src, sp, b, 0);
    return b;
}

/* 4:1 mux tree over 4 reg16 outputs for one bit; sel decoded externally */
static Component *mux4(Circuit *sub, const char *p, int bit,
                       Component *r0, Component *r1,
                       Component *r2, Component *r3,
                       Component **sel)
{
    Component *t[4], *u[2], *out;
    Component *regs[4] = { r0, r1, r2, r3 };
    for (int s = 0; s < 4; s++) {
        t[s] = g(sub, p, bit * 10 + s, G_AND);
        w(sub, regs[s], (uint32_t)bit, t[s], 0);
        w(sub, sel[s], 0, t[s], 1);
    }
    u[0] = g(sub, p, bit * 10 + 4, G_OR);
    u[1] = g(sub, p, bit * 10 + 5, G_OR);
    out  = g(sub, p, bit * 10 + 6, G_OR);
    w(sub, t[0], 0, u[0], 0); w(sub, t[1], 0, u[0], 1);
    w(sub, t[2], 0, u[1], 0); w(sub, t[3], 0, u[1], 1);
    w(sub, u[0], 0, out, 0);  w(sub, u[1], 0, out, 1);
    return out;
}

static void regfile_eval(Component *c)
{
    CompoundData *cd = compound_data(c);
    if (!cd) return;
    for (uint32_t i = 0; i < c->n_in; i++)
        component_set_in(cd->in_ports[i], 0, c->in[i]);
    (void)circuit_settle(cd->sub);
    int oe_a = sig_is_one(c->in[23]), oe_b = sig_is_one(c->in[24]);
    for (uint32_t i = 0; i < 16; i++)
        c->out[i] = oe_a ? cd->out_ports[i]->out[0] : SIG_Z;
    for (uint32_t i = 0; i < 16; i++)
        c->out[16 + i] = oe_b ? cd->out_ports[16 + i]->out[0] : SIG_Z;
}

static void regfile_clock(Component *c)
{
    CompoundData *cd = compound_data(c);
    if (!cd) return;
    (void)circuit_step(cd->sub); /* settles decode, clocks reg16s, settles muxes */
    regfile_eval(c);
}

/* Decode 2-bit select into 4 one-hot signals */
static void decode2(Circuit *sub, const char *p,
                    Component *s0, Component *s1, Component **sel)
{
    Component *n0 = g(sub, p, 0, G_NOT);
    Component *n1 = g(sub, p, 1, G_NOT);
    w(sub, s0, 0, n0, 0); w(sub, s1, 0, n1, 0);
    for (int i = 0; i < 4; i++) {
        sel[i] = g(sub, p, 2 + i, G_AND);
        w(sub, (i & 1) ? s0 : n0, 0, sel[i], 0);
        w(sub, (i & 2) ? s1 : n1, 0, sel[i], 1);
    }
}

Component *regfile4x16_create(const char *name)
{
    Circuit *sub = circuit_create();
    Component *in[25];
    char buf[32];
    for (int i = 0; i < 16; i++) {
        snprintf(buf, sizeof(buf), "din%d", i);
        in[i] = gate_create(circuit_strdup(sub, buf), G_BUF);
        if (!circuit_add(sub, in[i])) abort();
    }
    for (int i = 0; i < 9; i++) {
        snprintf(buf, sizeof(buf), "ctrl%d", i);
        in[16 + i] = gate_create(circuit_strdup(sub, buf), G_BUF);
        if (!circuit_add(sub, in[16 + i])) abort();
    }

    Component *dst_sel[4], *a_sel[4], *b_sel[4];
    decode2(sub, "ddec", in[16], in[17], dst_sel);
    decode2(sub, "adec", in[19], in[20], a_sel);
    decode2(sub, "bdec", in[21], in[22], b_sel);

    Component *regs[4];
    char rname[32];
    for (int r = 0; r < 4; r++) {
        snprintf(rname, sizeof(rname), "r%d", r);
        regs[r] = reg16_create(circuit_strdup(sub, rname));
        if (!circuit_add(sub, regs[r])) abort();
        for (int i = 0; i < 16; i++) w(sub, in[i], 0, regs[r], (uint32_t)i);
        Component *we = g(sub, "we", r, G_AND);
        w(sub, dst_sel[r], 0, we, 0); w(sub, in[18], 0, we, 1);
        w(sub, we, 0, regs[r], 16);
    }

    Component *outs[32];
    char ob[32];
    for (int i = 0; i < 16; i++) {
        snprintf(ob, sizeof(ob), "a%d", i);
        outs[i] = outp(sub, ob, mux4(sub, "ma", i, regs[0], regs[1], regs[2], regs[3], a_sel), 0);
        snprintf(ob, sizeof(ob), "b%d", i);
        outs[16 + i] = outp(sub, ob, mux4(sub, "mb", i, regs[0], regs[1], regs[2], regs[3], b_sel), 0);
    }

    Component *c = compound_create(name, "REGFILE4X16", 25, 32, sub, in, outs);
    compound_set_eval(c, regfile_eval);
    compound_set_clock(c, regfile_clock);
    return c;
}

void regfile4x16_force(Component *rf, int reg, uint16_t value)
{
    if (!rf || reg < 0 || reg > 3) return;
    CompoundData *cd = compound_data(rf);
    if (!cd) return;
    for (size_t i = 0; i < cd->sub->n_comps; i++) {
        Component *comp = cd->sub->comps[i];
        char name[16];
        snprintf(name, sizeof(name), "r%d", reg);
        if (comp->name && strcmp(comp->name, name) == 0) {
            reg16_force(comp, value);
            break;
        }
    }
    regfile_eval(rf);
}

uint16_t regfile4x16_value(const Component *rf, int reg)
{
    if (!rf || reg < 0 || reg > 3) return 0;
    CompoundData *cd = compound_data(rf);
    if (!cd) return 0;
    char name[16];
    snprintf(name, sizeof(name), "r%d", reg);
    for (size_t i = 0; i < cd->sub->n_comps; i++) {
        Component *comp = cd->sub->comps[i];
        if (comp->name && strcmp(comp->name, name) == 0)
            return reg16_value(comp);
    }
    return 0;
}
