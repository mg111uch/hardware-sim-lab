#ifndef OHL_CPU16_H
#define OHL_CPU16_H

#include "component.h"
#include "circuit.h"
#include "tiny_accel.h"
#include <stdint.h>
#include <stdio.h>

/* OHL-16 CPU (L3 architecture-level component):
 * owns ALU16, REGFILE4X16, PC16, IR16, RAM16, BUS16, DEC16 subcomponents and
 * implements FETCH/DECODE/EXEC microphases, all 11 OHL-16 opcodes, sequential
 * microcoded MUL/DIV, and a TRAP vector table.
 *
 * External ports:
 *   in[0..15]  = io_in_char (keyboard / READ_CHAR data)
 *   in[16]     = reset
 *   out[0..15] = io_out_char (PRINT_CHAR / debug char)
 *   out[16]    = halted
 *   out[17]    = trap_active
 *   out[18]    = char_strobe (SIG_1 on cycles that print a character)
 *   out[19..34]= npu_bus_out (16-bit command/data to NPU4)
 *   out[35]    = npu_load_w (weight row strobe)
 *   out[36]    = npu_load_a (activation row strobe)
 *   out[37]    = npu_exec   (matmul strobe)
 *   out[38]    = npu_read   (result read strobe)
 *   in[17..32] = npu_bus_in (16-bit result from NPU4)
 *   in[33]     = npu_done
 *   out[39..54]= gpu_bus_out (16-bit command/data to GPU4)
 *   out[55..58]= gpu load_w/load_a/exec/read strobes
 *   in[34..49] = gpu_bus_in (16-bit result from GPU4)
 *   in[50]     = gpu_done
 *   out[59..74]= fpga_bus_out (16-bit command/data to FPGA)
 *   out[75..78]= fpga load_w/load_a/exec/read strobes
 *   in[51..66] = fpga_bus_in (16-bit result from FPGA)
 *   in[67]     = fpga_done
 *   out[79..94]= tsu_bus_out (16-bit command/data to TSU)
 *   out[95..98]= tsu load_w/load_a/exec/read strobes
 *   in[68..83] = tsu_bus_in (16-bit result from TSU)
 *   in[84]     = tsu_done
 *   out[99..114]= qpu_bus_out (16-bit command/data to QPU)
 *   out[115..118]= qpu load_w/load_a/exec/read strobes
 *   in[85..100]= qpu_bus_in (16-bit result from QPU)
 *   in[101]    = qpu_done
 */
Component *cpu16_create(const char *name);
int      cpu16_set_xpu_mask(Component *cpu, uint8_t mask); /* bits 0..4: NPU/GPU/FPGA/TSU/QPU */
/* Internal datapath circuit (read-only hierarchy inspection). */
Circuit  *cpu16_subcircuit(const Component *cpu);

int      cpu16_load_disk(Component *cpu, const char *disk_filename);
int      cpu16_load_disk_bytes(Component *cpu, const uint8_t *bytes, size_t len);
int      cpu16_boot_embedded(Component *cpu);
int      cpu16_power_on(Component *cpu);
int      cpu16_write_mem(Component *cpu, uint16_t addr, uint16_t value);
int      cpu16_read_mem(const Component *cpu, uint16_t addr, uint16_t *out);
int      cpu16_disk_word(const Component *cpu, uint16_t index, uint16_t *out);
int      cpu16_set_reg(Component *cpu, int reg, uint16_t value);
uint16_t cpu16_get_reg(const Component *cpu, int reg);
uint16_t cpu16_get_pc(const Component *cpu);
int      cpu16_halted(const Component *cpu);
int      cpu16_zero_flag(const Component *cpu);
uint16_t cpu16_out_char(const Component *cpu);
void     cpu16_set_in_char(Component *cpu, uint16_t ch);
void     cpu16_set_stdin(Component *cpu, const char *text);
int      cpu16_feed_stdin(Component *cpu, const char *text);
int      cpu16_console(const Component *cpu, char *buf, int cap);
int      cpu16_set_trap_handler(Component *cpu, int code, uint16_t addr);
uint64_t cpu16_cycles(const Component *cpu);
uint64_t cpu16_instructions(const Component *cpu);
uint8_t  cpu16_last_opcode(const Component *cpu);

/* Execute one instruction (all microphases). Returns 0 if still running,
 * 1 if halted, -1 on error. */
int cpu16_step_instruction(Component *cpu);
/* Run up to max_instructions instructions; if console != NULL, writes the
 * CPU's console transcript to it. Returns number of instructions executed. */
int cpu16_run(Component *cpu, int max_instructions, FILE *console);

/* Tiny-LLM accelerator descriptor/status path (banked SRAM + DMA + fused
 * activation via NPU4 tiled GEMM). */
int  cpu16_tiny_set_desc(Component *cpu, const TinyAccelDesc *desc);
int  cpu16_tiny_run_desc(Component *cpu);
int  cpu16_tiny_status(const Component *cpu);
const TinyAccelStats *cpu16_tiny_stats(const Component *cpu);
int  cpu16_tiny_sram_write(Component *cpu, uint16_t addr, uint16_t word);
int  cpu16_tiny_sram_read(const Component *cpu, uint16_t addr, uint16_t *out);
int  cpu16_tiny_dma(Component *cpu, uint16_t dst_addr, const uint16_t *src,
                    int words);
int  cpu16_tiny_dma_disk(Component *cpu, uint16_t dst_addr,
                         uint16_t disk_index, int words);
int  cpu16_tiny_demo(Component *cpu);

#endif
