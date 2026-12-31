#include "gates.h"
#include "signal.h"

#include <stdlib.h>

static Signal nand_eval(Signal a, Signal b) { return sig_nand(a, b); }
static Signal not_nand(Signal a)            { return sig_nand(a, a); }
static Signal and_nand(Signal a, Signal b)  { return not_nand(nand_eval(a, b)); }
static Signal or_nand(Signal a, Signal b)   { return nand_eval(not_nand(a), not_nand(b)); }
static Signal xor_nand(Signal a, Signal b)
{
    Signal n = nand_eval(a, b);
    return nand_eval(nand_eval(a, n), nand_eval(b, n));
}

static void gate_eval(Component *c)
{
    Signal a = c->n_in > 0 ? c->in[0] : SIG_X;
    Signal b = c->n_in > 1 ? c->in[1] : SIG_X;
    GateKind k = (GateKind)(uintptr_t)c->data;

    switch (k) {
    case G_NAND: c->out[0] = nand_eval(a, b); break;
    case G_NOT:  c->out[0] = not_nand(a);     break;
    case G_AND:  c->out[0] = and_nand(a, b);  break;
    case G_OR:   c->out[0] = or_nand(a, b);   break;
    case G_XOR:  c->out[0] = xor_nand(a, b);  break;
    case G_NOR:  c->out[0] = sig_not(or_nand(a, b)); break;
    case G_BUF:  c->out[0] = c->n_in ? a : SIG_X; break;
    default:     c->out[0] = SIG_X; break;
    }
}

const char *gate_kind_name(GateKind kind)
{
    switch (kind) {
    case G_NAND: return "NAND";
    case G_NOT:  return "NOT";
    case G_AND:  return "AND";
    case G_OR:   return "OR";
    case G_XOR:  return "XOR";
    case G_NOR:  return "NOR";
    case G_BUF:  return "BUF";
    default:     return "?";
    }
}

Component *gate_create(const char *name, GateKind kind)
{
    uint32_t n_in = (kind == G_NOT || kind == G_BUF) ? 1 : 2;
    Component *c = component_create(name, gate_kind_name(kind),
                                    n_in, 1, gate_eval, NULL,
                                    (void *)(uintptr_t)kind, NULL);
    if (!c) abort();
    return c;
}
