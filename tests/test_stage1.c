#include "test.h"
#include "circuit.h"
#include "clock.h"
#include "bus.h"
#include "memory.h"
#include "signal.h"

#include <stdint.h>

void test_stage1(void)
{
    /* 16-bit bus with two tri-state drivers */
    Circuit *c = circuit_create();
    Component *d0 = bus16_create("drv0", 1);
    Component *d1 = bus16_create("drv1", 1);
    Component *bus = bus16_create("bus", 2);
    circuit_add(c, d0); circuit_add(c, d1); circuit_add(c, bus);
    for (int i = 0; i < 16; i++) {
        circuit_connect(c, d0, (uint32_t)i, bus, (uint32_t)i);
        circuit_connect(c, d1, (uint32_t)i, bus, (uint32_t)16 + (uint32_t)i);
    }
    OHL_EQ(circuit_schedule(c), 0, "bus schedule");

    /* Only driver 0 active */
    bus_set_word(d0, 0, 0xABCD);
    bus_set_word(d1, 0, SIG_Z);
    for (int i = 0; i < 16; i++) component_set_in(d1, (uint32_t)i, SIG_Z);
    OHL_EQ(circuit_step(c), 0, "bus step one driver");
    OHL_EQ(bus_out_word(bus, 0), 0xABCD, "bus passes driver 0");

    /* Both drivers agree */
    OHL_EQ(circuit_step(c), 0, "bus step agree");
    OHL_EQ(bus_out_word(bus, 0), 0xABCD, "bus agrees");

    /* No driver -> high-Z */
    for (int i = 0; i < 16; i++) {
        component_set_in(d0, (uint32_t)i, SIG_Z);
        component_set_in(d1, (uint32_t)i, SIG_Z);
    }
    OHL_EQ(circuit_step(c), 0, "bus step no driver");
    for (int i = 0; i < 16; i++)
        OHL_EQ(component_out(bus, (uint32_t)i), SIG_Z, "bus undriven is Z");

    /* Conflicting drivers -> X */
    component_set_in(d0, 0, SIG_1);
    component_set_in(d1, 0, SIG_0);
    OHL_EQ(circuit_step(c), 0, "bus step conflict");
    OHL_EQ(component_out(bus, 0), SIG_X, "bus contention is X");
    circuit_destroy(c);

    /* Address decoder */
    c = circuit_create();
    Component *dec = addr_decoder16_create("dec");
    circuit_add(c, dec);
    bus_set_word(dec, 0, 0x0020);
    OHL_EQ(circuit_step(c), 0, "decoder step RAM");
    OHL_EQ(component_out(dec, 0), SIG_1, "cs_ram active for 0x0020");
    OHL_EQ(component_out(dec, 1), SIG_0, "cs_disk inactive");
    bus_set_word(dec, 0, 0xFF02);
    OHL_EQ(circuit_step(c), 0, "decoder step disk");
    OHL_EQ(component_out(dec, 0), SIG_0, "cs_ram inactive");
    OHL_EQ(component_out(dec, 1), SIG_1, "cs_disk active for 0xFF02");
    bus_set_word(dec, 0, 0x1234);
    OHL_EQ(circuit_step(c), 0, "decoder step none");
    OHL_EQ(component_out(dec, 2), SIG_1, "cs_none active");
    component_set_in(dec, 0, SIG_X);
    OHL_EQ(circuit_step(c), 0, "decoder step unknown");
    OHL_EQ(component_out(dec, 0), SIG_X, "unknown address -> X selects");
    circuit_destroy(c);

    /* 256x16 RAM via signal-level bus interface */
    c = circuit_create();
    Component *ram = ram16_create("ram0");
    circuit_add(c, ram);
    uint16_t val = 0;
    OHL_EQ(ram16_write_word(ram, 0x7F, 0xBEEF), 0, "direct word write");
    OHL_EQ(ram16_read_word(ram, 0x7F, &val), 0, "direct word read");
    OHL_EQ(val, 0xBEEF, "direct word value");

    /* Signal-level write: addr=0x42, data=0x1234, we=1, oe=0 */
    bus_set_word(ram, 0, 0x0042);
    bus_set_word(ram, 8, 0x1234);
    component_set_in(ram, 24, SIG_1);
    component_set_in(ram, 25, SIG_0);
    OHL_EQ(circuit_step(c), 0, "ram signal write");
    OHL_EQ(ram16_read_word(ram, 0x42, &val), 0, "ram read after signal write");
    OHL_EQ(val, 0x1234, "ram signal write value");

    /* Signal-level read with oe=1 -> data_out, oe=0 -> all Z */
    component_set_in(ram, 24, SIG_0);
    component_set_in(ram, 25, SIG_1);
    OHL_EQ(circuit_step(c), 0, "ram signal read");
    OHL_EQ(bus_out_word(ram, 0), 0x1234, "ram data_out");
    component_set_in(ram, 25, SIG_0);
    OHL_EQ(circuit_step(c), 0, "ram disabled");
    OHL_EQ(component_out(ram, 0), SIG_Z, "ram data_out Z when oe=0");
    circuit_destroy(c);

    /* Boot sector + directory load from actual basics-OS/disk.img */
    c = circuit_create();
    Component *dram = ram16_create("main_ram");
    Component *disk = disk16_create("disk0");
    circuit_add(c, dram); circuit_add(c, disk);
    OHL_EQ(system_load_disk_image(dram, disk, "basics-OS/disk.img"), 0,
           "load basics-OS disk image");

    uint16_t w = 0;
    OHL_EQ(ram16_read_word(dram, 0, &w), 0, "read boot word 0");
    OHL_EQ(w, 0x1110, "kernel[0] = LOAD R1, 16");
    OHL_EQ(ram16_read_word(dram, 1, &w), 0, "read boot word 1");
    OHL_EQ(w, 0x800A, "kernel[1] = TRAP 10 (PUT_STR)");
    OHL_EQ(ram16_read_word(dram, 2, &w), 0, "read boot word 2");
    OHL_EQ(w, 0x8007, "kernel[2] = TRAP 7 (guest shell)");
    OHL_EQ(ram16_read_word(dram, 127, &w), 0, "read guest shell vector");
    OHL_EQ(w, 75, "guest SHELL entry offset = 75");
    OHL_EQ(ram16_read_word(dram, 128, &w), 0, "read directory count");
    OHL_EQ(w, 3, "3 files in directory");
    OHL_EQ(ram16_read_word(dram, 129, &w), 0, "read PROG name w1");
    OHL_EQ(w, 0x5052, "directory entry PROG");
    OHL_EQ(ram16_read_word(dram, 132, &w), 0, "read PROG size");
    OHL_EQ(w, 4, "PROG size = 4 words");

    /* Disk controller MMIO read: reg2 returns disk[block*128 + offset] */
    bus_set_word(disk, 0, 2);    /* reg_sel = 2 (data word) */
    bus_set_word(disk, 2, 0);    /* data_in (unused) */
    component_set_in(disk, 18, SIG_0);
    component_set_in(disk, 19, SIG_1);
    OHL_EQ(circuit_step(c), 0, "disk MMIO step");
    OHL_EQ(bus_out_word(disk, 0), 0x1110, "disk MMIO data_out = boot word 0");

    /* Select block 2 (PROG), offset 0 via registers 0 and 1 */
    component_set_in(disk, 19, SIG_0);
    bus_set_word(disk, 0, 0);    /* reg 0 = block */
    bus_set_word(disk, 2, 2);
    component_set_in(disk, 18, SIG_1);
    OHL_EQ(circuit_step(c), 0, "disk set block");
    bus_set_word(disk, 0, 1);    /* reg 1 = offset */
    bus_set_word(disk, 2, 0);
    OHL_EQ(circuit_step(c), 0, "disk set offset");
    component_set_in(disk, 18, SIG_0);
    bus_set_word(disk, 0, 2);    /* reg 2 = data */
    component_set_in(disk, 19, SIG_1);
    OHL_EQ(circuit_step(c), 0, "disk read PROG[0]");
    OHL_EQ(bus_out_word(disk, 0), 0x1005, "PROG[0] = LOAD R0, 5");
    OHL_EQ(disk16_read_word(disk, 3, 0, &w), 0, "read TXT[0] directly");
    OHL_EQ(w, 0x1048, "TXT[0] = LOAD R0, 72 ('H')");
    circuit_destroy(c);
}
