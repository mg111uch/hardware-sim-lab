#ifndef OHL_SIGNAL_H
#define OHL_SIGNAL_H

#include <stdint.h>

/* Four-valued logic (0, 1, unknown, high-impedance).
 * Values are encoded so that X and Z can be distinguished from known bits. */
typedef uint8_t Signal;

#define SIG_Z 0x0u
#define SIG_0 0x1u
#define SIG_1 0x2u
#define SIG_X 0x3u

Signal sig_not(Signal a);
Signal sig_and(Signal a, Signal b);
Signal sig_or(Signal a, Signal b);
Signal sig_xor(Signal a, Signal b);
Signal sig_nand(Signal a, Signal b);
Signal sig_nor(Signal a, Signal b);

int     sig_is_known(Signal a);
int     sig_is_one(Signal a);
Signal  sig_from_bit(int bit);
uint8_t sig_to_bit(Signal a);
const char *sig_name(Signal a);

#endif
