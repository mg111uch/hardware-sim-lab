#ifndef OHL_API_H
#define OHL_API_H

#include <stdint.h>

/* Handle-based C API shared by native tests and the browser (WASM).
 * No raw pointers cross the JS/WASM boundary: circuits and components are
 * referenced by small positive integer handles. Negative values are errors. */
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif
#ifndef EMSCRIPTEN_KEEPALIVE
#define EMSCRIPTEN_KEEPALIVE
#endif

#define OHL_OK          0
#define OHL_ERR_HANDLE -1
#define OHL_ERR_ARG    -2
#define OHL_ERR_WIRE   -3
#define OHL_ERR_LOOP   -4
#define OHL_ERR_NOMEM  -5
#define OHL_ERR_STATE  -6

/* Component kind codes (stable; JS palette uses the same numbers) */
enum {
    OHL_K_NAND  = 0,
    OHL_K_NOT   = 1,
    OHL_K_AND   = 2,
    OHL_K_OR    = 3,
    OHL_K_XOR   = 4,
    OHL_K_NOR   = 5,
    OHL_K_BUF   = 6,
    OHL_K_DFF   = 10,
    OHL_K_REG8  = 11,
    OHL_K_RAM16  = 20,
    OHL_K_DISK16 = 21,
    OHL_K_BUS16  = 22,
    OHL_K_DEC16  = 23,
    OHL_K_SCREEN = 24,
    OHL_K_NPU4   = 25,
    OHL_K_GPU4   = 26,
    OHL_K_LUT4    = 27,
    OHL_K_FDCE    = 28,
    OHL_K_BRAM    = 29,
    OHL_K_HALF_ADDER  = 30,
    OHL_K_FULL_ADDER  = 31,
    OHL_K_ADDER8_C    = 32,
    OHL_K_ADDER16     = 33,
    OHL_K_ALU16       = 34,
    OHL_K_REG16       = 35,
    OHL_K_PC16        = 36,
    OHL_K_IR16        = 37,
    OHL_K_REGFILE4X16 = 38,
    OHL_K_CPU16 = 40,
    OHL_K_FPGA = 41,
    OHL_K_TSU = 42,
    OHL_K_FABRIC = 43,
    OHL_K_QPU = 44
};

/* Lifecycle */
EMSCRIPTEN_KEEPALIVE int  ohl_api_init(void);
EMSCRIPTEN_KEEPALIVE void ohl_api_shutdown(void);

/* Circuits */
EMSCRIPTEN_KEEPALIVE int ohl_circuit_create(void);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_destroy(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_schedule(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_step(int cid, int cycles);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_settle(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_reset(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_cycles(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_count(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_wire_count(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_component_id(int cid, int index);
EMSCRIPTEN_KEEPALIVE int ohl_circuit_wire(int cid, int index,
                                          int *src_id, int *sp,
                                          int *dst_id, int *dp);

/* Components and wires */
EMSCRIPTEN_KEEPALIVE int ohl_component_create(int cid, int kind, const char *name);
EMSCRIPTEN_KEEPALIVE int ohl_component_kind(int id);
EMSCRIPTEN_KEEPALIVE int ohl_component_owner(int id);
EMSCRIPTEN_KEEPALIVE int ohl_find_component(int cid, const char *name);
EMSCRIPTEN_KEEPALIVE int ohl_component_name(int id, char *buf, int cap);
EMSCRIPTEN_KEEPALIVE int ohl_component_n_in(int id);
EMSCRIPTEN_KEEPALIVE int ohl_component_n_out(int id);
EMSCRIPTEN_KEEPALIVE int ohl_component_input(int id, int port);
EMSCRIPTEN_KEEPALIVE int ohl_component_output(int id, int port);
EMSCRIPTEN_KEEPALIVE int ohl_set_input(int id, int port, int sig);
EMSCRIPTEN_KEEPALIVE int ohl_force_dff(int id, int sig);
EMSCRIPTEN_KEEPALIVE int ohl_force_reg8(int id, uint8_t value);
EMSCRIPTEN_KEEPALIVE int ohl_connect(int cid, int src_id, int sp, int dst_id, int dp);
EMSCRIPTEN_KEEPALIVE int ohl_wire_remove(int cid, int index);
EMSCRIPTEN_KEEPALIVE int ohl_component_destroy(int id);

/* Structured state for rendering: [n_in, n_out, in[0..], out[0..]] per component */
EMSCRIPTEN_KEEPALIVE int ohl_signal_buffer(int cid, uint8_t *buf, int cap);

/* Topology-only JSON export (JS owns x/y coordinates and merges them on save) */
EMSCRIPTEN_KEEPALIVE int ohl_circuit_to_json(int cid, char *buf, int cap);

/* Register handles for components created by C builder helpers */
EMSCRIPTEN_KEEPALIVE int ohl_api_sync_handles(int cid);

/* SCREEN16 character display attached to CPU16 output */
EMSCRIPTEN_KEEPALIVE int ohl_screen_attach(int screen_id, int cpu_id);
EMSCRIPTEN_KEEPALIVE int ohl_screen_detach(int screen_id);
EMSCRIPTEN_KEEPALIVE int ohl_screen_text(int screen_id, char *buf, int cap);
EMSCRIPTEN_KEEPALIVE int ohl_screen_clear(int screen_id);
EMSCRIPTEN_KEEPALIVE int ohl_npu4_result(int id, int row);
EMSCRIPTEN_KEEPALIVE int ohl_gpu4_result(int id, int row);
EMSCRIPTEN_KEEPALIVE int ohl_gpu4_set_lanes(int id, int lanes);
EMSCRIPTEN_KEEPALIVE int ohl_gpu4_lanes(int id);
EMSCRIPTEN_KEEPALIVE int ohl_gpu4_set_thread_blocks(int id, int blocks);
EMSCRIPTEN_KEEPALIVE int ohl_gpu4_thread_blocks(int id);
EMSCRIPTEN_KEEPALIVE int ohl_gpu4_lane_peek(int id, int lane);
EMSCRIPTEN_KEEPALIVE int ohl_gpu4_shared_peek(int id, int which, int r, int c);
/* FPGA fabric primitives */
EMSCRIPTEN_KEEPALIVE int ohl_lut4_set_table(int id, int table);
EMSCRIPTEN_KEEPALIVE int ohl_lut4_get_table(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_ff_force(int id, int sig);
EMSCRIPTEN_KEEPALIVE int ohl_bram_create(int cid, const char *name, int addr_bits, int width);
EMSCRIPTEN_KEEPALIVE int ohl_bram_write(int id, int addr, int value);
EMSCRIPTEN_KEEPALIVE int ohl_bram_read(int id, int addr);
/* Compound FPGA fabric block (20-in/17-out XPU bus) */
EMSCRIPTEN_KEEPALIVE int ohl_fpga_load_w(int id, int table);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_load_a(int id, int word);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_exec(int id, int addr);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_read(int id, int addr);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_write(int id, int addr, int word);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_clear(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_result(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_done(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_table(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_wr_ptr(int id);
/* CPU-attached programmable FPGA fabric (4 LUT4+FDCE, BRAM16, REG16, 2 pointers) */
EMSCRIPTEN_KEEPALIVE int ohl_fpga_reset_config(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_lut_table(int id, int tile, int table);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_get_lut_table(int id, int tile);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_lut_in(int id, int tile, int pin, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_ff_d(int id, int tile, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_ff_ce(int id, int tile, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_ff_clr(int id, int tile, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_out_bit(int id, int bit, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_tick(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_eval_result(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_force_ff(int id, int tile, int sig);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_ff_value(int id, int tile);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_node_value(int id, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_reg(int id, int value);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_get_reg(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_wr_ptr(int id, int value);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_set_rd_ptr(int id, int value);
EMSCRIPTEN_KEEPALIVE int ohl_fpga_rd_ptr(int id);
/* 8-p-bit TSU sampler (Ising / Boltzmann / stochastic matmul mapping) */
EMSCRIPTEN_KEEPALIVE int ohl_tsu_load_w(int id, int word);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_load_a(int id, int word);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_set_seed(int id, int seed);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_seed(int id);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_clear(int id);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_run(int id, int sweeps, int beta_start_q4, int beta_end_q4);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_read(int id, int addr);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_state(int id);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_energy(int id);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_done(int id);
EMSCRIPTEN_KEEPALIVE int ohl_tsu_cycles(int id);
/* Programmable FPGA fabric (8 LUT4 + 8 FDCE configurable routing) */
EMSCRIPTEN_KEEPALIVE int ohl_fabric_reset(int id);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_set_lut(int id, int tile, int table);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_get_lut(int id, int tile);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_set_lut_in(int id, int tile, int pin, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_set_ff_d(int id, int tile, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_set_ff_ce(int id, int tile, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_set_ff_clr(int id, int tile, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_set_out(int id, int out_pin, int node);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_force_ff(int id, int tile, int sig);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_get_ff(int id, int tile);
EMSCRIPTEN_KEEPALIVE int ohl_fabric_node_value(int id, int node);
/* 2-qubit quantum processor (state vector, gates, probabilities, benchmark) */
EMSCRIPTEN_KEEPALIVE int ohl_qpu_reset(int id);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_set_seed(int id, int seed);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_set_noise(int id, int permille);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_gate_h(int id, int qubit);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_gate_x(int id, int qubit);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_gate_z(int id, int qubit);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_gate_rz(int id, int qubit, int angle_index);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_gate_cnot(int id, int control, int target);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_apply_encoded(int id, int word);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_measure(int id);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_measured(int id);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_probability_q16(int id, int state);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_bloch_z_q14(int id, int qubit);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_amplitude(int id, int state, int imag);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_bell(int id);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_deutsch_jozsa(int id, int balanced);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_grover2(int id, int marked);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_done(int id);
EMSCRIPTEN_KEEPALIVE int ohl_qpu_cycles(int id);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_set_xpu_mask(int id, int mask);
EMSCRIPTEN_KEEPALIVE int ohl_screen_char_count(int screen_id);
EMSCRIPTEN_KEEPALIVE int ohl_screen_echo(int screen_id, const char *text);
EMSCRIPTEN_KEEPALIVE int ohl_screen_backspace(int screen_id);

/* 16-bit memory system (Stage 1) */
EMSCRIPTEN_KEEPALIVE int ohl_bus16_create(int cid, const char *name, int drivers);
EMSCRIPTEN_KEEPALIVE int ohl_ram16_write(int id, uint16_t addr, uint16_t value);
EMSCRIPTEN_KEEPALIVE int ohl_ram16_read(int id, uint16_t addr);
EMSCRIPTEN_KEEPALIVE int ohl_ram16_load_block(int id, const char *disk_filename,
                                              uint16_t block, uint16_t dst_addr,
                                              uint16_t count);
EMSCRIPTEN_KEEPALIVE int ohl_disk16_load(int id, const char *disk_filename);
EMSCRIPTEN_KEEPALIVE int ohl_disk16_word(int id, uint16_t block, uint16_t offset);
EMSCRIPTEN_KEEPALIVE int ohl_system_load_disk(int ram_id, int disk_id,
                                              const char *disk_filename);

/* Hierarchy inspection: read-only views of a compound/CPU16 subcircuit */
EMSCRIPTEN_KEEPALIVE int ohl_compound_has_sub(int id);
EMSCRIPTEN_KEEPALIVE int ohl_compound_view(int id);
EMSCRIPTEN_KEEPALIVE int ohl_close_views(void);

/* Stage 2: compound components and 16-bit sequential elements */
EMSCRIPTEN_KEEPALIVE int ohl_compound_count(int id);
EMSCRIPTEN_KEEPALIVE int ohl_reg16_force(int id, uint16_t value);
EMSCRIPTEN_KEEPALIVE int ohl_reg16_value(int id);
EMSCRIPTEN_KEEPALIVE int ohl_pc16_force(int id, uint16_t value);
EMSCRIPTEN_KEEPALIVE int ohl_pc16_value(int id);
EMSCRIPTEN_KEEPALIVE int ohl_regfile4x16_force(int id, int reg, uint16_t value);
EMSCRIPTEN_KEEPALIVE int ohl_regfile4x16_value(int id, int reg);

/* Stage 3: OHL-16 CPU control */
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_load_disk(int id, const char *disk_filename);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_boot_embedded(int id);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_power_on(int id);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_write_mem(int id, uint16_t addr, uint16_t value);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_read_mem(int id, uint16_t addr);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_disk_word(int id, uint16_t index);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_set_reg(int id, int reg, uint16_t value);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_get_reg(int id, int reg);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_step(int id, int count);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_halted(int id);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_pc(int id);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_out_char(int id);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_set_in_char(int id, uint16_t ch);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_set_stdin(int id, const char *text);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_feed_stdin(int id, const char *text);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_console(int id, char *buf, int cap);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_set_trap_handler(int id, int code, uint16_t addr);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_cycles(int id);
EMSCRIPTEN_KEEPALIVE int ohl_cpu16_instructions(int id);

/* Built-in demo circuits / diagram catalogue */
EMSCRIPTEN_KEEPALIVE int ohl_demo_adder(int cid);
EMSCRIPTEN_KEEPALIVE int ohl_demo_list_json(char *buf, int cap);
EMSCRIPTEN_KEEPALIVE int ohl_demo_load(int cid, const char *id);

#endif
