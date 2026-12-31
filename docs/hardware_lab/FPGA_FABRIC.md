# Programmable FPGA Fabric

Reusable fabric block (`fpga/fpga_fabric.{h,c}`, kind `FABRIC` = 43):
**8 LUT4 + 8 FDCE tiles** with configurable node routing and a common circuit
clock. One component can be reprogrammed as different combinational or
sequential circuits instead of wiring new primitives.

## Pins and internal nodes

- External pins: `in[0..7]`, `out[0..7]`
- Node numbers (26):
  - `0..7`   primary inputs
  - `8..15`  tile LUT outputs
  - `16..23` tile FF outputs (`Q`)
  - `24` const 0, `25` const 1
- Per tile: 16-bit LUT table, 4 input node selects, and D / CE / CLR node
  selects for its FDCE. Each output pin selects any node. All FFs update
  simultaneously on the OHL circuit clock edge (CLR > CE > hold).

## C API (`fpga_fabric.h`)

- `fabric_create`, `fabric_config_default`, `fabric_configure`,
  `fabric_reset_config`, `fabric_get_config`
- `fabric_set_lut/get_lut`, `fabric_set_lut_in`, `fabric_set_ff_d/ce/clr`,
  `fabric_set_out`, `fabric_force_ff`, `fabric_get_ff`, `fabric_node_value`
- `FabricConfig` packs the complete configuration for snapshots/bitstreams.
- WASM/browser API: `ohl_fabric_*` exposed through `web/api.js`; sidebar
  **Fabric** tab presets + terminal `fabric [id] adder|counter|reset`.

## Reuse example

Same fabric block configured as:

1. **Full adder** (`fpga_fabric` demo): tile0 LUT `0x6996` (3-input parity)
   → sum on `out0`; tile1 LUT `0x00E8` (majority) → carry on `out1`.
2. **2-bit counter**: tile0/tile1 LUT `0x5555` (`NOT Q` feedback), FF outputs
   `16/17`, CE0=1, CE1=Q0, CLR from `in0`; outputs `out0=Q0`, `out1=Q1`.

Default config is combinational pass-through (`out_i = in_i`).
