#ifndef OHL_FPGA_FABRIC_H
#define OHL_FPGA_FABRIC_H

#include "component.h"
#include <stdint.h>

/* Minimal programmable FPGA fabric: 8 logic tiles, each with a LUT4 and an
 * FDCE, plus configurable node routing. One reusable block can be programmed
 * as different combinational/sequential circuits via FabricConfig or setters.
 *
 * External pins: in[0..7], out[0..7].
 * Internal nodes (26):
 *   0..7    primary inputs
 *   8..15   tile LUT outputs
 *   16..23  tile FF outputs (Q)
 *   24      constant 0
 *   25      constant 1
 * Each LUT takes 4 selected nodes; each FF takes configurable D/CE/CLR nodes.
 * All FFs clock together on the OHL circuit clock edge. */
#define FABRIC_NIN        8
#define FABRIC_NOUT       8
#define FABRIC_NTILES     8
#define FABRIC_LUT_BASE   FABRIC_NIN
#define FABRIC_FF_BASE    (FABRIC_LUT_BASE + FABRIC_NTILES)
#define FABRIC_NODE_ZERO  (FABRIC_FF_BASE + FABRIC_NTILES)
#define FABRIC_NODE_ONE   (FABRIC_NODE_ZERO + 1)
#define FABRIC_NNODES     (FABRIC_NODE_ONE + 1)

typedef struct {
    uint16_t lut[FABRIC_NTILES];
    uint8_t  lut_in[FABRIC_NTILES][4];
    uint8_t  ff_d[FABRIC_NTILES];
    uint8_t  ff_ce[FABRIC_NTILES];
    uint8_t  ff_clr[FABRIC_NTILES];
    uint8_t  out_sel[FABRIC_NOUT];
} FabricConfig;

Component *fabric_create(const char *name);
void       fabric_config_default(FabricConfig *cfg);
int        fabric_configure(Component *fab, const FabricConfig *cfg);
int        fabric_reset_config(Component *fab);

int        fabric_set_lut(Component *fab, int tile, uint16_t table);
uint16_t   fabric_get_lut(const Component *fab, int tile);
int        fabric_set_lut_in(Component *fab, int tile, int pin, int node);
int        fabric_set_ff_d(Component *fab, int tile, int node);
int        fabric_set_ff_ce(Component *fab, int tile, int node);
int        fabric_set_ff_clr(Component *fab, int tile, int node);
int        fabric_set_out(Component *fab, int out_pin, int node);
int        fabric_get_config(const Component *fab, FabricConfig *cfg);
void       fabric_force_ff(Component *fab, int tile, Signal q);
Signal     fabric_get_ff(const Component *fab, int tile);
Signal     fabric_node_value(const Component *fab, int node);

#endif
