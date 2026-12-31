#include "fpga_block.h"
#include "fpga_prims.h"
#include "compound.h"
#include "flipflop.h"
#include "reg16.h"
#include "signal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    FpgaBlockConfig cfg;
    Signal ff[FPGA_TILES];
    Signal nodes[FPGA_NODES];
    Component *bram, *result, *done, *wr, *rd;
    Component *lut[FPGA_TILES], *ff_comp[FPGA_TILES];
} FpgaBlockState;

static FpgaBlockState *state_of(Component *fpga)
{
    if (!fpga || strcmp(fpga->kind, "FPGA") != 0) return NULL;
    CompoundData *cd = compound_data(fpga);
    return cd ? (FpgaBlockState *)cd->user : NULL;
}

static const FpgaBlockState *cstate_of(const Component *fpga)
{
    return fpga && strcmp(fpga->kind, "FPGA") == 0
           ? (const FpgaBlockState *)compound_data(fpga)->user : NULL;
}

static Signal lut_eval_signal(uint16_t table, const Signal in[4])
{
    int fixed = 0, unknowns[4], n_unknown = 0;
    for (int i = 0; i < 4; i++) {
        if (in[i] == SIG_1) fixed |= (1 << i);
        else if (in[i] != SIG_0) unknowns[n_unknown++] = i;
    }
    if (n_unknown == 0) return sig_from_bit((table >> fixed) & 1u);
    int seen0 = 0, seen1 = 0;
    for (int mask = 0; mask < (1 << n_unknown); mask++) {
        int idx = fixed;
        for (int u = 0; u < n_unknown; u++)
            if ((mask >> u) & 1) idx |= (1 << unknowns[u]);
        if ((table >> idx) & 1u) seen1 = 1;
        else seen0 = 1;
    }
    if (seen0 && seen1) return SIG_X;
    return seen1 ? SIG_1 : SIG_0;
}

static int node_ok(int node) { return node >= 0 && node < FPGA_NODES; }

static void sync_child_luts(FpgaBlockState *st)
{
    for (int k = 0; k < FPGA_TILES; k++)
        if (st->lut[k]) (void)lut4_set_table(st->lut[k], st->cfg.lut[k]);
}

static void sync_child_ffs(FpgaBlockState *st)
{
    for (int k = 0; k < FPGA_TILES; k++)
        if (st->ff_comp[k]) fdce_force(st->ff_comp[k], st->ff[k]);
}

static void compute_nodes(FpgaBlockState *st, const Component *fpga)
{
    Signal *n = st->nodes;
    for (int i = 0; i < 16; i++) n[FPGA_NODE_DATA0 + i] = fpga->in[i];
    for (int k = 0; k < FPGA_TILES; k++) n[FPGA_NODE_FF0 + k] = st->ff[k];
    uint32_t raw = 0;
    uint16_t rda = (uint16_t)(pc16_value(st->rd) & 0xFFu);
    if (bram_read_word(st->bram, rda, &raw) != 0) raw = 0;
    for (int b = 0; b < 16; b++)
        n[FPGA_NODE_BRAM0 + b] = sig_from_bit((int)((raw >> b) & 1u));
    uint16_t regv = reg16_value(st->result);
    for (int b = 0; b < 16; b++)
        n[FPGA_NODE_REG0 + b] = sig_from_bit((regv >> b) & 1u);
    uint16_t wrv = pc16_value(st->wr), rdv = pc16_value(st->rd);
    for (int b = 0; b < 16; b++) {
        n[FPGA_NODE_WRP0 + b] = sig_from_bit((wrv >> b) & 1u);
        n[FPGA_NODE_RDP0 + b] = sig_from_bit((rdv >> b) & 1u);
    }
    for (int k = 0; k < FPGA_TILES; k++) n[FPGA_NODE_LUT0 + k] = SIG_0;
    n[FPGA_NODE_ZERO] = SIG_0;
    n[FPGA_NODE_ONE] = SIG_1;
    int converged = 0;
    for (int iter = 0; iter < 32; iter++) {
        int changed = 0;
        for (int k = 0; k < FPGA_TILES; k++) {
            Signal in[4];
            for (int p = 0; p < 4; p++) in[p] = n[st->cfg.lut_in[k][p]];
            Signal nv = lut_eval_signal(st->cfg.lut[k], in);
            if (nv != n[FPGA_NODE_LUT0 + k]) {
                n[FPGA_NODE_LUT0 + k] = nv;
                changed = 1;
            }
        }
        if (!changed) { converged = 1; break; }
    }
    if (!converged)
        for (int k = 0; k < FPGA_TILES; k++) n[FPGA_NODE_LUT0 + k] = SIG_X;
}

uint16_t fpga_block_eval_result(Component *fpga)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return 0;
    compute_nodes(st, fpga);
    uint16_t out = 0;
    for (int k = 0; k < 4; k++)
        if (st->nodes[st->cfg.out_sel[k]] == SIG_1) out |= (uint16_t)(1u << k);
    return out;
}

void fpga_block_config_default(FpgaBlockConfig *cfg)
{
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    for (int k = 0; k < FPGA_TILES; k++) {
        cfg->lut[k] = 0x6996u;
        for (int p = 0; p < 4; p++)
            cfg->lut_in[k][p] = (uint8_t)(FPGA_NODE_BRAM0 + 4 * k + p);
        cfg->ff_d[k] = (uint8_t)(FPGA_NODE_LUT0 + k);
        cfg->ff_ce[k] = (uint8_t)FPGA_NODE_ONE;
        cfg->ff_clr[k] = (uint8_t)FPGA_NODE_ZERO;
        cfg->out_sel[k] = (uint8_t)(FPGA_NODE_LUT0 + k);
    }
}

static int config_ok(const FpgaBlockConfig *cfg)
{
    if (!cfg) return 0;
    for (int k = 0; k < FPGA_TILES; k++) {
        for (int p = 0; p < 4; p++)
            if (!node_ok(cfg->lut_in[k][p])) return 0;
        if (!node_ok(cfg->ff_d[k]) || !node_ok(cfg->ff_ce[k]) ||
            !node_ok(cfg->ff_clr[k])) return 0;
    }
    for (int k = 0; k < 4; k++)
        if (!node_ok(cfg->out_sel[k])) return 0;
    return 1;
}

int fpga_block_configure(Component *fpga, const FpgaBlockConfig *cfg)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || !config_ok(cfg)) return -1;
    st->cfg = *cfg;
    sync_child_luts(st);
    compute_nodes(st, fpga);
    return 0;
}

int fpga_block_get_config(const Component *fpga, FpgaBlockConfig *cfg)
{
    const FpgaBlockState *st = cstate_of(fpga);
    if (!st || !cfg) return -1;
    *cfg = st->cfg;
    return 0;
}

int fpga_block_set_lut(Component *fpga, int tile, uint16_t table)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES) return -1;
    st->cfg.lut[tile] = table;
    sync_child_luts(st);
    compute_nodes(st, fpga);
    return 0;
}

uint16_t fpga_block_get_lut(const Component *fpga, int tile)
{
    const FpgaBlockState *st = cstate_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES) return 0;
    return st->cfg.lut[tile];
}

int fpga_block_set_lut_in(Component *fpga, int tile, int pin, int node)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES ||
        pin < 0 || pin >= 4 || !node_ok(node)) return -1;
    st->cfg.lut_in[tile][pin] = (uint8_t)node;
    compute_nodes(st, fpga);
    return 0;
}

int fpga_block_set_ff_d(Component *fpga, int tile, int node)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES || !node_ok(node)) return -1;
    st->cfg.ff_d[tile] = (uint8_t)node;
    return 0;
}

int fpga_block_set_ff_ce(Component *fpga, int tile, int node)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES || !node_ok(node)) return -1;
    st->cfg.ff_ce[tile] = (uint8_t)node;
    return 0;
}

int fpga_block_set_ff_clr(Component *fpga, int tile, int node)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES || !node_ok(node)) return -1;
    st->cfg.ff_clr[tile] = (uint8_t)node;
    return 0;
}

int fpga_block_set_out(Component *fpga, int bit, int node)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || bit < 0 || bit >= 4 || !node_ok(node)) return -1;
    st->cfg.out_sel[bit] = (uint8_t)node;
    return 0;
}

void fpga_block_tick(Component *fpga)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    compute_nodes(st, fpga);
    Signal nxt[FPGA_TILES];
    memcpy(nxt, st->ff, sizeof(nxt));
    for (int k = 0; k < FPGA_TILES; k++) {
        Signal clr = st->nodes[st->cfg.ff_clr[k]];
        Signal ce = st->nodes[st->cfg.ff_ce[k]];
        Signal d = st->nodes[st->cfg.ff_d[k]];
        if (clr == SIG_1) nxt[k] = SIG_0;
        else if (ce == SIG_1) nxt[k] = d;
    }
    memcpy(st->ff, nxt, sizeof(nxt));
    sync_child_ffs(st);
    compute_nodes(st, fpga);
}

static void fpga_block_clock(Component *c)
{
    fpga_block_tick(c);
}

Signal fpga_block_ff_value(const Component *fpga, int tile)
{
    const FpgaBlockState *st = cstate_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES) return SIG_X;
    return st->ff[tile];
}

void fpga_block_force_ff(Component *fpga, int tile, Signal q)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || tile < 0 || tile >= FPGA_TILES || (unsigned)q > SIG_X) return;
    st->ff[tile] = q;
    sync_child_ffs(st);
    compute_nodes(st, fpga);
}

Signal fpga_block_node_value(const Component *fpga, int node)
{
    FpgaBlockState *st = state_of((Component *)fpga);
    if (!st || !node_ok(node)) return SIG_X;
    compute_nodes(st, fpga);
    return st->nodes[node];
}

void fpga_block_set_reg(Component *fpga, uint16_t value)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    reg16_force(st->result, value);
    compute_nodes(st, fpga);
}

uint16_t fpga_block_get_reg(const Component *fpga)
{
    const FpgaBlockState *st = cstate_of(fpga);
    return st ? reg16_value(st->result) : 0;
}

void fpga_block_set_wr_ptr(Component *fpga, uint16_t value)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    pc16_force(st->wr, value);
    compute_nodes(st, fpga);
}

void fpga_block_set_rd_ptr(Component *fpga, uint16_t value)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    pc16_force(st->rd, value);
    compute_nodes(st, fpga);
}

uint16_t fpga_block_rd_ptr(const Component *fpga)
{
    const FpgaBlockState *st = cstate_of(fpga);
    return st ? (uint16_t)(pc16_value(st->rd) & 0xFFu) : 0;
}

Component *fpga_block_create(const char *name)
{
    FpgaBlockState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    for (int k = 0; k < FPGA_TILES; k++) st->ff[k] = SIG_0;

    Circuit *sub = circuit_create();
    Component *in_ports[20], *out_ports[17];
    for (int i = 0; i < 20; i++) {
        char nm[24];
        snprintf(nm, sizeof(nm), "bus_in_%d", i);
        in_ports[i] = compound_in(sub, nm);
    }
    st->bram = bram16_create(circuit_strdup(sub, "u_bram"));
    if (circuit_add(sub, st->bram)) {}
    for (int k = 0; k < FPGA_TILES; k++) {
        char nm[24];
        snprintf(nm, sizeof(nm), "u_lut%d", k);
        st->lut[k] = lut4_create(circuit_strdup(sub, nm), 0x6996u);
        if (circuit_add(sub, st->lut[k])) {}
        snprintf(nm, sizeof(nm), "u_ff%d", k);
        st->ff_comp[k] = fdce_create(circuit_strdup(sub, nm));
        if (circuit_add(sub, st->ff_comp[k])) {}
        fdce_force(st->ff_comp[k], SIG_0);
    }
    st->result = reg16_create(circuit_strdup(sub, "u_result"));
    if (circuit_add(sub, st->result)) {}
    st->done = dff_create(circuit_strdup(sub, "u_done"));
    if (circuit_add(sub, st->done)) {}
    st->wr = pc16_create(circuit_strdup(sub, "u_wrpc"));
    if (circuit_add(sub, st->wr)) {}
    st->rd = pc16_create(circuit_strdup(sub, "u_rdpc"));
    if (circuit_add(sub, st->rd)) {}
    for (uint32_t i = 0; i < 16; i++)
        if (circuit_connect(sub, in_ports[i], 0, st->bram, 8 + i) != 0) abort();
    for (uint32_t i = 0; i < 16; i++) {
        char nm[24];
        snprintf(nm, sizeof(nm), "bus_out_%d", (int)i);
        out_ports[i] = compound_out(sub, nm, st->result, i);
    }
    out_ports[16] = compound_out(sub, "bus_out_done", st->done, 0);
    if (circuit_schedule(sub) != 0) abort();
    Component *c = compound_create(name, "FPGA", 20, 17, sub,
                                   in_ports, out_ports);
    compound_set_user(c, st, free);
    compound_set_clock(c, fpga_block_clock);
    fpga_block_config_default(&st->cfg);
    sync_child_luts(st);
    reg16_force(st->result, 0);
    dff_force(st->done, SIG_0);
    pc16_force(st->wr, 0);
    pc16_force(st->rd, 0);
    compute_nodes(st, c);
    if (c->eval) c->eval(c);
    return c;
}

void fpga_block_load_w(Component *fpga, uint16_t table)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    FpgaBlockConfig cfg;
    fpga_block_config_default(&cfg);
    for (int k = 0; k < FPGA_TILES; k++) cfg.lut[k] = table;
    (void)fpga_block_configure(fpga, &cfg);
    if (fpga->eval) fpga->eval(fpga);
}

void fpga_block_load_a(Component *fpga, uint16_t word)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    uint16_t addr = (uint16_t)(pc16_value(st->wr) & 0xFFu);
    if (bram_write_word(st->bram, addr, word) != 0) return;
    pc16_force(st->wr, (uint16_t)((addr + 1u) & 0xFFu));
    compute_nodes(st, fpga);
}

void fpga_block_write_word(Component *fpga, uint16_t addr, uint16_t word)
{
    FpgaBlockState *st = state_of(fpga);
    if (st) (void)bram_write_word(st->bram, addr & 0xFFu, word);
}

int fpga_block_read_word(Component *fpga, uint16_t addr, uint16_t *out)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st || !out) return -1;
    uint32_t v = 0;
    if (bram_read_word(st->bram, addr & 0xFFu, &v) != 0) return -1;
    *out = (uint16_t)v;
    return 0;
}

void fpga_block_exec(Component *fpga, uint16_t addr)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    pc16_force(st->rd, (uint16_t)(addr & 0xFFu));
    uint16_t out = fpga_block_eval_result(fpga);
    for (int k = 0; k < FPGA_TILES; k++)
        st->ff[k] = ((out >> k) & 1u) ? SIG_1 : SIG_0;
    sync_child_ffs(st);
    reg16_force(st->result, out);
    dff_force(st->done, SIG_1);
    compute_nodes(st, fpga);
    if (fpga->eval) fpga->eval(fpga);
}

void fpga_block_read(Component *fpga, uint16_t addr)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    pc16_force(st->rd, (uint16_t)(addr & 0xFFu));
    uint32_t raw = 0;
    if (bram_read_word(st->bram, addr & 0xFFu, &raw) != 0) raw = 0;
    reg16_force(st->result, (uint16_t)raw);
    dff_force(st->done, SIG_0);
    compute_nodes(st, fpga);
    if (fpga->eval) fpga->eval(fpga);
}

void fpga_block_clear(Component *fpga)
{
    FpgaBlockState *st = state_of(fpga);
    if (!st) return;
    pc16_force(st->wr, 0);
    pc16_force(st->rd, 0);
    reg16_force(st->result, 0);
    dff_force(st->done, SIG_0);
    for (int k = 0; k < FPGA_TILES; k++) st->ff[k] = SIG_0;
    sync_child_ffs(st);
    compute_nodes(st, fpga);
    if (fpga->eval) fpga->eval(fpga);
}

int fpga_block_done(const Component *fpga)
{
    const FpgaBlockState *st = cstate_of(fpga);
    return st && st->done->out[0] == SIG_1 ? 1 : 0;
}

uint16_t fpga_block_result(const Component *fpga)
{
    const FpgaBlockState *st = cstate_of(fpga);
    return st ? reg16_value(st->result) : 0;
}

uint16_t fpga_block_table(const Component *fpga)
{
    const FpgaBlockState *st = cstate_of(fpga);
    return st ? st->cfg.lut[0] : 0;
}

uint16_t fpga_block_wr_ptr(const Component *fpga)
{
    const FpgaBlockState *st = cstate_of(fpga);
    return st ? (uint16_t)(pc16_value(st->wr) & 0xFFu) : 0;
}
