/* Stage 1 demo: load basics-OS/disk.img into the OHL-16 RAM + disk controller
 * and display the boot sector and FS directory words. */
#include "ohl_api.h"

#include <stdio.h>

int main(void)
{
    if (ohl_api_init() != OHL_OK) return 1;
    int cid = ohl_circuit_create();
    int ram = ohl_component_create(cid, OHL_K_RAM16, "ram0");
    int disk = ohl_component_create(cid, OHL_K_DISK16, "disk0");
    int bus = ohl_bus16_create(cid, "bus16", 2);
    int dec = ohl_component_create(cid, OHL_K_DEC16, "dec16");
    if (ram < 0 || disk < 0 || bus < 0 || dec < 0) return 1;

    if (ohl_system_load_disk(ram, disk, "basics-OS/disk.img") != OHL_OK) {
        fprintf(stderr, "Failed to load basics-OS/disk.img (run from lab root)\n");
        return 1;
    }

    printf("OHL-16 Stage 1: boot sector and directory from basics-OS/disk.img\n");
    printf("RAM[0..3]   = %04X %04X %04X %04X\n",
           ohl_ram16_read(ram, 0), ohl_ram16_read(ram, 1),
           ohl_ram16_read(ram, 2), ohl_ram16_read(ram, 3));
    printf("RAM[22]     = %04X (TRAP 7 = shell)\n", ohl_ram16_read(ram, 22));
    printf("RAM[128]    = %04X (file count)\n", ohl_ram16_read(ram, 128));
    printf("RAM[129..132] = %04X %04X %04X %04X (PROG entry)\n",
           ohl_ram16_read(ram, 129), ohl_ram16_read(ram, 130),
           ohl_ram16_read(ram, 131), ohl_ram16_read(ram, 132));
    printf("DISK PROG[0]= %04X, DISK TXT[0] = %04X\n",
           ohl_disk16_word(disk, 2, 0), ohl_disk16_word(disk, 3, 0));

    ohl_circuit_destroy(cid);
    ohl_api_shutdown();
    return 0;
}
