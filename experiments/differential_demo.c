/* Stage 5 differential demo: run the guest OS from basics-OS/disk.img on
 * OHL CPU16 + NPU4 with stdin, print console to stdout and final state to
 * stderr in the same format as basics-OS/vm --dump-state. */
#include "circuit.h"
#include "cpu16.h"
#include "gpu4.h"
#include "npu4.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    Circuit *c = circuit_create();
    Component *cpu = cpu16_create("cpu16");
    Component *npu = npu4_create("npu4");
    Component *gpu = gpu4_create("gpu4");
    circuit_add(c, cpu);
    circuit_add(c, npu);
    circuit_add(c, gpu);
    for (int i = 0; i < 16; i++) {
        circuit_connect(c, cpu, 19 + (uint32_t)i, npu, (uint32_t)i);
        circuit_connect(c, npu, (uint32_t)i, cpu, 17 + (uint32_t)i);
        circuit_connect(c, cpu, 39 + (uint32_t)i, gpu, (uint32_t)i);
        circuit_connect(c, gpu, (uint32_t)i, cpu, 34 + (uint32_t)i);
    }
    for (int s = 0; s < 4; s++) {
        circuit_connect(c, cpu, 35 + (uint32_t)s, npu, 16 + (uint32_t)s);
        circuit_connect(c, cpu, 55 + (uint32_t)s, gpu, 16 + (uint32_t)s);
    }
    circuit_connect(c, npu, 16, cpu, 33);
    circuit_connect(c, gpu, 16, cpu, 50);

    if (cpu16_load_disk(cpu, "basics-OS/disk.img") != 0) {
        fprintf(stderr, "Failed to load basics-OS/disk.img (run from lab root)\n");
        return 1;
    }
    static char input[8192];
    size_t n = fread(input, 1, sizeof(input) - 1, stdin);
    input[n] = '\0';
    cpu16_set_stdin(cpu, input);
    cpu16_run(cpu, 100000, NULL);

    char transcript[131072];
    (void)cpu16_console(cpu, transcript, (int)sizeof(transcript));
    fputs(transcript, stdout);
    fprintf(stderr,
            "FINAL R0=%u R1=%u R2=%u R3=%u PC=%u RUNNING=%d CYCLES=%llu INSTRUCTIONS=%llu\n",
            (unsigned)cpu16_get_reg(cpu, 0), (unsigned)cpu16_get_reg(cpu, 1),
            (unsigned)cpu16_get_reg(cpu, 2), (unsigned)cpu16_get_reg(cpu, 3),
            (unsigned)cpu16_get_pc(cpu), cpu16_halted(cpu) ? 0 : 1,
            (unsigned long long)cpu16_cycles(cpu),
            (unsigned long long)cpu16_instructions(cpu));
    circuit_destroy(c);
    return 0;
}
