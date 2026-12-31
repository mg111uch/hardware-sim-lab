#include "debugger.h"
#include "signal.h"

static void dump_signals(const char *tag, const Signal *s, uint32_t n, FILE *out)
{
    fprintf(out, "%s[", tag);
    for (uint32_t i = 0; i < n; i++)
        fprintf(out, "%s%s", i ? "," : "", sig_name(s[i]));
    fprintf(out, "]");
}

void debugger_dump(const Circuit *c, FILE *out)
{
    if (!c || !out) return;
    fprintf(out, "cycle %llu:\n", (unsigned long long)c->cycles);
    for (size_t i = 0; i < c->n_comps; i++) {
        const Component *comp = c->comps[i];
        fprintf(out, "  %-14s %-6s ", comp->name, comp->kind);
        dump_signals("in", comp->in, comp->n_in, out);
        fprintf(out, " -> ");
        dump_signals("out", comp->out, comp->n_out, out);
        fputc('\n', out);
    }
}

void debugger_bus8(const char *label, Component **bus, FILE *out)
{
    if (!label || !bus || !out) return;
    uint8_t v = 0;
    int unknown = 0;
    for (int i = 0; i < 8; i++) {
        if (!sig_is_known(bus[i]->out[0])) unknown = 1;
        else if (sig_is_one(bus[i]->out[0])) v |= (uint8_t)(1u << i);
    }
    if (unknown) {
        fprintf(out, "%s = XXXXXXXX (unknown)\n", label);
        return;
    }
    fprintf(out, "%s = 0x%02X (", label, v);
    for (int i = 7; i >= 0; i--) fputc((v & (1u << i)) ? '1' : '0', out);
    fprintf(out, ")\n");
}
