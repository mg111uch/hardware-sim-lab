#include "signal.h"

#include <assert.h>

static int known(Signal a)
{
    return a == SIG_0 || a == SIG_1;
}

Signal sig_not(Signal a)
{
    if (a == SIG_0) return SIG_1;
    if (a == SIG_1) return SIG_0;
    return SIG_X;
}

Signal sig_and(Signal a, Signal b)
{
    if (a == SIG_0 || b == SIG_0) return SIG_0;
    if (!known(a) || !known(b)) return SIG_X;
    return SIG_1;
}

Signal sig_or(Signal a, Signal b)
{
    if (a == SIG_1 || b == SIG_1) return SIG_1;
    if (!known(a) || !known(b)) return SIG_X;
    return SIG_0;
}

Signal sig_xor(Signal a, Signal b)
{
    if (!known(a) || !known(b)) return SIG_X;
    return (a == b) ? SIG_0 : SIG_1;
}

Signal sig_nand(Signal a, Signal b)
{
    return sig_not(sig_and(a, b));
}

Signal sig_nor(Signal a, Signal b)
{
    return sig_not(sig_or(a, b));
}

int sig_is_known(Signal a)
{
    return known(a);
}

int sig_is_one(Signal a)
{
    return a == SIG_1;
}

Signal sig_from_bit(int bit)
{
    return bit ? SIG_1 : SIG_0;
}

uint8_t sig_to_bit(Signal a)
{
    assert(known(a));
    return (a == SIG_1) ? 1u : 0u;
}

const char *sig_name(Signal a)
{
    switch (a) {
    case SIG_Z: return "Z";
    case SIG_0: return "0";
    case SIG_1: return "1";
    case SIG_X: return "X";
    default:    return "?";
    }
}
