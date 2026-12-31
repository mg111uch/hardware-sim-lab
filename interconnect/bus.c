#include "bus.h"
#include "signal.h"

#include <assert.h>
#include <stdlib.h>

void bus_set_word(Component *c, uint32_t base, uint16_t v)
{
    for (int i = 0; i < 16; i++)
        component_set_in(c, base + (uint32_t)i, sig_from_bit((v >> i) & 1u));
}

void bus_drive_word(Component *c, uint32_t base, uint16_t v)
{
    assert(c && base + 16u <= c->n_out);
    for (int i = 0; i < 16; i++)
        c->out[base + (uint32_t)i] = sig_from_bit((v >> i) & 1u);
}

uint16_t bus_get_word(const Component *c, uint32_t base)
{
    uint16_t v = 0;
    for (int i = 0; i < 16; i++)
        if (sig_is_one(c->in[base + (uint32_t)i])) v |= (uint16_t)(1u << i);
    return v;
}

uint16_t bus_out_word(const Component *c, uint32_t base)
{
    uint16_t v = 0;
    for (int i = 0; i < 16; i++)
        if (sig_is_one(c->out[base + (uint32_t)i])) v |= (uint16_t)(1u << i);
    return v;
}

int bus_word_known(const Component *c, uint32_t base)
{
    for (int i = 0; i < 16; i++)
        if (!sig_is_known(c->in[base + (uint32_t)i])) return 0;
    return 1;
}

static void bus16_eval(Component *c)
{
    uint32_t n = (uint32_t)(uintptr_t)c->data;
    for (int bit = 0; bit < 16; bit++) {
        Signal val = SIG_Z;
        int conflict = 0;
        for (uint32_t d = 0; d < n; d++) {
            Signal s = c->in[d * 16u + (uint32_t)bit];
            if (s == SIG_Z) continue;
            if (!sig_is_known(s)) { conflict = 1; break; }
            if (val == SIG_Z) val = s;
            else if (val != s) { conflict = 1; break; }
        }
        c->out[bit] = conflict ? SIG_X : val;
    }
}

Component *bus16_create(const char *name, uint32_t n_drivers)
{
    if (n_drivers == 0) n_drivers = 1;
    Component *c = component_create(name, "BUS16",
                                    n_drivers * 16u, 16u, bus16_eval, NULL,
                                    (void *)(uintptr_t)n_drivers, NULL);
    if (!c) abort();
    return c;
}

static void decoder_eval(Component *c)
{
    if (!bus_word_known(c, 0)) {
        c->out[0] = SIG_X; c->out[1] = SIG_X; c->out[2] = SIG_X;
        return;
    }
    uint16_t addr = bus_get_word(c, 0);
    int ram = (addr < 0x0100u);
    int disk = (addr >= 0xFF00u && addr < 0xFF04u);
    c->out[0] = sig_from_bit(ram);
    c->out[1] = sig_from_bit(disk);
    c->out[2] = sig_from_bit(!ram && !disk);
}

Component *addr_decoder16_create(const char *name)
{
    Component *c = component_create(name, "DEC16", 16, 3,
                                    decoder_eval, NULL, NULL, NULL);
    if (!c) abort();
    return c;
}
