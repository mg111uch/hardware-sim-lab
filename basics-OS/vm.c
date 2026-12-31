#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu/cpu.h"
#include "memory/memory.h"

int main(int argc, char *argv[]) {
    const char *disk_filename = "disk.img";
    int dump_state = getenv("OHL_DUMP_STATE") != NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dump-state") == 0) dump_state = 1;
        else disk_filename = argv[i];
    }

    VM vm;
    vm_init(&vm);

    if (!load_boot_sector(vm.memory, disk_filename)) {
        return 1;
    }

    vm_run(&vm, disk_filename);
    if (dump_state) {
        fprintf(stderr,
                "FINAL R0=%u R1=%u R2=%u R3=%u PC=%u RUNNING=%d CYCLES=%llu INSTRUCTIONS=%llu\n",
                (unsigned)vm.registers[0], (unsigned)vm.registers[1],
                (unsigned)vm.registers[2], (unsigned)vm.registers[3],
                (unsigned)vm.pc, (int)vm.running,
                (unsigned long long)vm.cycles,
                (unsigned long long)vm.instructions);
    }
    return 0;
}
