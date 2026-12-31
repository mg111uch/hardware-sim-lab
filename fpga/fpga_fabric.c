#include "fpga_fabric.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    FabricConfig cfg;
    Signal ff[FABRIC_NTILES];
    Signal nodes[FABRIC_NNODES];
} FabricState;

static FabricState *state_of(Component *fab)
{
    return fab && strcmp(fab->kind, "FABRIC") == 0
           ? (FabricState *)fab->data : NULL;
}

static const FabricState *cstate_of(const Component *fab)
{
    return fab && strcmp(fab->kind, "FABRIC") == 0
           ? (const FabricState *)fab->data : NULL;
}

static int node_ok(int node)
{
    return node >= 0 && node < FABRIC_NNODES;
}

static Signal lut_eval_signal(uint16_t table, const Signal in[4])
{
    int fixed = 0, unknowns[4], n_unknown = 0;
    for (int i = 0; i < 4; i++) {
        if (in[i] == SIG_1) fixed |= (1 << i);
        else if (in[i] != SIG_0) unknowns[n_unknown++] = i;
    }
    if (n_unknown == 0)
        return sig_from_bit((table >> fixed) & 1u);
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

static void compute_nodes(const FabricState *st, const Signal *inputs,
                          Signal nodes[FABRIC_NNODES])
{
    for (int i = 0; i < FABRIC_NIN; i++) nodes[i] = inputs[i];
    for (int i = 0; i < FABRIC_NTILES; i++)
        nodes[FABRIC_FF_BASE + i] = st->ff[i];
    nodes[FABRIC_NODE_ZERO] = SIG_0;
    nodes[FABRIC_NODE_ONE] = SIG_1;
    for (int i = 0; i < FABRIC_NTILES; i++)
        nodes[FABRIC_LUT_BASE + i] = SIG_0;
    int converged = 0;
    for (int iter = 0; iter < 32; iter++) {
        int changed = 0;
        for (int t = 0; t < FABRIC_NTILES; t++) {
            Signal in[4];
            for (int k = 0; k < 4; k++)
                in[k] = nodes[st->cfg.lut_in[t][k]];
            Signal nv = lut_eval_signal(st->cfg.lut[t], in);
            if (nv != nodes[FABRIC_LUT_BASE + t]) {
                nodes[FABRIC_LUT_BASE + t] = nv;
                changed = 1;
            }
        }
        if (!changed) { converged = 1; break; }
    }
    if (!converged)
        for (int t = 0; t < FABRIC_NTILES; t++)
            nodes[FABRIC_LUT_BASE + t] = SIG_X;
}

static void fabric_update(Component *c)
{
    FabricState *st = (FabricState *)c->data;
    if (!st) return;
    compute_nodes(st, c->in, st->nodes);
    for (int o = 0; o < FABRIC_NOUT; o++)
        c->out[o] = st->nodes[st->cfg.out_sel[o]];
}

static void fabric_eval(Component *c)
{
    fabric_update(c);
}

static void fabric_clock(Component *c)
{
    FabricState *st = (FabricState *)c->data;
    if (!st) return;
    Signal nodes[FABRIC_NNODES], nxt[FABRIC_NTILES];
    compute_nodes(st, c->in, nodes);
    memcpy(nxt, st->ff, sizeof(nxt));
    for (int t = 0; t < FABRIC_NTILES; t++) {
        Signal clr = nodes[st->cfg.ff_clr[t]];
        Signal ce = nodes[st->cfg.ff_ce[t]];
        Signal d = nodes[st->cfg.ff_d[t]];
        if (clr == SIG_1) nxt[t] = SIG_0;
        else if (ce == SIG_1) nxt[t] = d;
    }
    memcpy(st->ff, nxt, sizeof(nxt));
    fabric_update(c);
}

void fabric_config_default(FabricConfig *cfg)
{
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    for (int t = 0; t < FABRIC_NTILES; t++) {
        cfg->lut[t] = 0;
        for (int k = 0; k < 4; k++) cfg->lut_in[t][k] = FABRIC_NODE_ZERO;
        cfg->ff_d[t] = (uint8_t)(FABRIC_LUT_BASE + t);
        cfg->ff_ce[t] = (uint8_t)FABRIC_NODE_ONE;
        cfg->ff_clr[t] = (uint8_t)FABRIC_NODE_ZERO;
    }
    for (int o = 0; o < FABRIC_NOUT; o++) cfg->out_sel[o] = (uint8_t)o;
}

static int config_ok(const FabricConfig *cfg)
{
    if (!cfg) return 0;
    for (int t = 0; t < FABRIC_NTILES; t++) {
        for (int k = 0; k < 4; k++)
            if (!node_ok(cfg->lut_in[t][k])) return 0;
        if (!node_ok(cfg->ff_d[t]) || !node_ok(cfg->ff_ce[t]) ||
            !node_ok(cfg->ff_clr[t])) return 0;
    }
    for (int o = 0; o < FABRIC_NOUT; o++)
        if (!node_ok(cfg->out_sel[o])) return 0;
    return 1;
}

int fabric_configure(Component *fab, const FabricConfig *cfg)
{
    FabricState *st = state_of(fab);
    if (!st || !config_ok(cfg)) return -1;
    st->cfg = *cfg;
    fabric_update(fab);
    return 0;
}

int fabric_reset_config(Component *fab)
{
    FabricState *st = state_of(fab);
    if (!st) return -1;
    fabric_config_default(&st->cfg);
    fabric_update(fab);
    return 0;
}

int fabric_get_config(const Component *fab, FabricConfig *cfg)
{
    const FabricState *st = cstate_of(fab);
    if (!st || !cfg) return -1;
    *cfg = st->cfg;
    return 0;
}

int fabric_set_lut(Component *fab, int tile, uint16_t table)
{
    FabricState *st = state_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES) return -1;
    st->cfg.lut[tile] = table;
    fabric_update(fab);
    return 0;
}

uint16_t fabric_get_lut(const Component *fab, int tile)
{
    const FabricState *st = cstate_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES) return 0;
    return st->cfg.lut[tile];
}

int fabric_set_lut_in(Component *fab, int tile, int pin, int node)
{
    FabricState *st = state_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES ||
        pin < 0 || pin >= 4 || !node_ok(node)) return -1;
    st->cfg.lut_in[tile][pin] = (uint8_t)node;
    fabric_update(fab);
    return 0;
}

int fabric_set_ff_d(Component *fab, int tile, int node)
{
    FabricState *st = state_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES || !node_ok(node))
        return -1;
    st->cfg.ff_d[tile] = (uint8_t)node;
    fabric_update(fab);
    return 0;
}

int fabric_set_ff_ce(Component *fab, int tile, int node)
{
    FabricState *st = state_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES || !node_ok(node))
        return -1;
    st->cfg.ff_ce[tile] = (uint8_t)node;
    fabric_update(fab);
    return 0;
}

int fabric_set_ff_clr(Component *fab, int tile, int node)
{
    FabricState *st = state_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES || !node_ok(node))
        return -1;
    st->cfg.ff_clr[tile] = (uint8_t)node;
    fabric_update(fab);
    return 0;
}

int fabric_set_out(Component *fab, int out_pin, int node)
{
    FabricState *st = state_of(fab);
    if (!st || out_pin < 0 || out_pin >= FABRIC_NOUT || !node_ok(node))
        return -1;
    st->cfg.out_sel[out_pin] = (uint8_t)node;
    fabric_update(fab);
    return 0;
}

void fabric_force_ff(Component *fab, int tile, Signal q)
{
    FabricState *st = state_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES || (unsigned)q > SIG_X) return;
    st->ff[tile] = q;
    fabric_update(fab);
}

Signal fabric_get_ff(const Component *fab, int tile)
{
    const FabricState *st = cstate_of(fab);
    if (!st || tile < 0 || tile >= FABRIC_NTILES) return SIG_X;
    return st->ff[tile];
}

Signal fabric_node_value(const Component *fab, int node)
{
    const FabricState *st = cstate_of(fab);
    if (!st || !node_ok(node)) return SIG_X;
    return st->nodes[node];
}

static void fabric_destroy(void *data) { free(data); }

Component *fabric_create(const char *name)
{
    FabricState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    fabric_config_default(&st->cfg);
    for (int t = 0; t < FABRIC_NTILES; t++) st->ff[t] = SIG_X;
    Component *c = component_create(name, "FABRIC", FABRIC_NIN, FABRIC_NOUT,
                                    fabric_eval, fabric_clock, st,
                                    fabric_destroy);
    if (!c) abort();
    fabric_update(c);
    return c;
}
