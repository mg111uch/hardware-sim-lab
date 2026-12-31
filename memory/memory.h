#ifndef OHL_MEMORY_H
#define OHL_MEMORY_H

#include "component.h"
#include <stdint.h>

/* OHL-16 memory system (256 x 16-bit words), signal-level ports:
 *   in[0..7]   = addr[7:0]
 *   in[8..23]  = data_in[15:0]
 *   in[24]     = we (write enable, sampled on clock edge)
 *   in[25]     = oe (output enable)
 *   out[0..15] = data_out[15:0] (SIG_Z when oe = 0)
 */
#define OHL_RAM16_WORDS 256
#define OHL_DISK_BLOCKS 16
#define OHL_DISK_BLOCK_WORDS 128
#define OHL_DISK_WORDS (OHL_DISK_BLOCKS * OHL_DISK_BLOCK_WORDS)

Component *ram16_create(const char *name);
int ram16_write_word(Component *ram, uint16_t addr, uint16_t value);
int ram16_read_word(const Component *ram, uint16_t addr, uint16_t *out);
int ram16_load_block(Component *ram, const char *disk_filename,
                     uint16_t block, uint16_t dst_addr, uint16_t count);

/* Memory-mapped disk controller backed by a host disk.img (little-endian words):
 *   in[0..1]   = reg_sel[1:0] (0=block, 1=offset, 2=data word, 3=status)
 *   in[2..17]  = data_in[15:0]
 *   in[18]     = we
 *   in[19]     = oe
 *   out[0..15] = data_out[15:0] (SIG_Z when oe = 0)
 */
Component *disk16_create(const char *name);
int disk16_load_file(Component *disk, const char *disk_filename);
int disk16_read_word(const Component *disk, uint16_t block, uint16_t offset,
                     uint16_t *out);

/* Attach disk image, load boot sector (block 0) into RAM 0..127 and
 * FS directory (block 1) into RAM 128..140. */
int system_load_disk_image(Component *ram, Component *disk,
                           const char *disk_filename);

#endif
