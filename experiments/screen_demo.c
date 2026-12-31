/* Screen demo: boot basics-OS on CPU16 and print the SCREEN16 display text. */
#include "ohl_api.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    if (ohl_api_init() != OHL_OK) return 1;
    int cid = ohl_circuit_create();
    if (ohl_demo_load(cid, "cpu16_xpus") != OHL_OK) {
        fprintf(stderr, "Failed to load cpu16_xpus demo (run from lab root)\n");
        return 1;
    }
    int cpu = ohl_find_component(cid, "cpu16");
    int scr = ohl_find_component(cid, "screen");
    if (ohl_cpu16_boot_embedded(cpu) != OHL_OK ||
        ohl_cpu16_set_stdin(cpu, "help\nls\ncat prog\nrun prog\nrun txt\nexit\n") != OHL_OK ||
        ohl_cpu16_step(cpu, 1000) != OHL_OK) return 1;
    char buf[8192];
    int len = ohl_screen_text(scr, buf, (int)sizeof(buf));
    if (len < 0) return 1;
    printf("%s", buf);
    ohl_circuit_destroy(cid);
    ohl_api_shutdown();
    return 0;
}
