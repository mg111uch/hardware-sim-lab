/* Stage 3 demo: OHL-16 CPU boots basics-OS/disk.img and runs the same
 * interactive session as the reference C VM. */
#include "cpu16.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    Component *cpu = cpu16_create("cpu0");
    if (cpu16_load_disk(cpu, "basics-OS/disk.img") != 0) {
        fprintf(stderr, "Failed to load basics-OS/disk.img (run from lab root)\n");
        return 1;
    }
    cpu16_set_stdin(cpu, "help\nls\ncat prog\nrun prog\nrun txt\nexit\n");
    cpu16_run(cpu, 20000, NULL);

    char transcript[8192];
    printf("%s", cpu16_console(cpu, transcript, sizeof(transcript)) >= 0 ? transcript : "");
    printf("--- instructions=%llu cycles=%llu halted=%d ---\n",
           (unsigned long long)cpu16_instructions(cpu),
           (unsigned long long)cpu16_cycles(cpu), cpu16_halted(cpu));
    return 0;
}
