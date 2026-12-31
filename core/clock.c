#include "clock.h"

int clock_step(Circuit *c, uint64_t n)
{
    for (uint64_t i = 0; i < n; i++)
        if (circuit_step(c) != 0) return -1;
    return 0;
}

void clock_info(const Circuit *c, FILE *out)
{
    if (!c || !out) return;
    fprintf(out, "cycles=%llu components=%zu wires=%zu\n",
            (unsigned long long)c->cycles, c->n_comps, c->n_wires);
}
