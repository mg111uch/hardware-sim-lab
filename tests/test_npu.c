#include "test.h"
#include "ohl_api.h"
#include "gpu4.h"
#include "npu4.h"
#include "signal.h"
#include <string.h>

static void drive_word(Component *c, uint16_t w)
{
    for (int i = 0; i < 16; i++)
        component_set_in(c, (uint32_t)i, sig_from_bit((w >> i) & 1u));
}

void test_npu(void)
{
    /* Direct NPU4 4x4 signed INT4 matmul vs C reference */
    Component *npu = npu4_create("npu0");
    OHL_CHECK(npu != NULL, "NPU4 created");
    OHL_EQ((int)npu->n_in, 20, "NPU4 input count");
    OHL_EQ((int)npu->n_out, 17, "NPU4 output count");

    static const int8_t A[4][4] = {
        { 1, 0, 1, 0 }, { 0, 1, 0, 1 }, { 1, 1, 0, 0 }, { 0, 0, 1, 1 }
    };
    static const int8_t B[4][4] = {
        { 1, 0, 0, 1 }, { 0, 1, 1, 0 }, { 1, 0, 1, 0 }, { 0, 1, 0, 1 }
    };
    int8_t ref[4][4] = {{0}};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            for (int k = 0; k < 4; k++)
                ref[i][j] += (int8_t)(A[i][k] * B[k][j]);

    for (int i = 0; i < 4; i++) {
        uint16_t aw = 0, bw = 0;
        for (int k = 0; k < 4; k++) {
            aw |= (uint16_t)(((uint8_t)A[i][k] & 0xFu) << (k * 4));
            bw |= (uint16_t)(((uint8_t)B[i][k] & 0xFu) << (k * 4));
        }
        drive_word(npu, bw);
        component_set_in(npu, 16, SIG_1); npu->clock(npu);
        component_set_in(npu, 16, SIG_0);
        drive_word(npu, aw);
        component_set_in(npu, 17, SIG_1); npu->clock(npu);
        component_set_in(npu, 17, SIG_0);
    }
    component_set_in(npu, 18, SIG_1); npu->clock(npu);
    component_set_in(npu, 18, SIG_0);
    for (int r = 0; r < 4; r++) npu->clock(npu); /* 4 PE-array row cycles */
    OHL_EQ(npu4_done(npu), 1, "NPU4 done after exec");
    OHL_EQ(npu4_matmul_cycles(npu), 4, "NPU4 4 PE-array row cycles");
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            uint16_t row = npu4_read_row(npu, r);
            int v = (int)((row >> (c * 4)) & 0xFu);
            if (v >= 8) v -= 16;
            OHL_EQ(v, ref[r][c], "NPU4 INT4 result matches C reference");
        }
    component_destroy(npu);

    /* CPU16 controls NPU4 over wires; guest OS matmul displayed on SCREEN16 */
    int cid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(cid, "cpu16_xpus"), OHL_OK, "load cpu16_xpus demo");
    OHL_EQ(ohl_circuit_count(cid), 7, "CPU16 + NPU4 + GPU4 + FPGA + TSU + QPU + SCREEN16");
    int cpu = ohl_find_component(cid, "cpu16");
    int scr = ohl_find_component(cid, "screen");
    char screen[8192];
    OHL_EQ(ohl_screen_text(scr, screen, (int)sizeof(screen)), 0,
           "screen starts powered off");
    OHL_EQ(ohl_cpu16_boot_embedded(cpu), OHL_OK, "boot embedded OS");
    OHL_EQ(ohl_cpu16_set_stdin(cpu, "matmul\nexit\n"), OHL_OK, "set matmul stdin");
    OHL_EQ(ohl_cpu16_step(cpu, 1000), OHL_OK, "run guest OS matmul");
    OHL_EQ(ohl_cpu16_halted(cpu), 1, "guest OS matmul session halted");
    int len = ohl_screen_text(scr, screen, (int)sizeof(screen));
    OHL_CHECK(len > 0, "screen text available");
    OHL_CHECK(strstr(screen, "[INT4 NPU4 4x4 MATMUL]:\n2 0 1 1\n0 2 1 1\n1 1 1 1\n1 1 1 1") != NULL,
              "NPU matmul output displayed on screen by CPU");
    OHL_EQ(ohl_circuit_destroy(cid), OHL_OK, "destroy NPU demo circuit");

    /* matmul on CPU16 + SCREEN16 with no NPU4 must report an error */
    int plain = ohl_circuit_create();
    int pcpu = ohl_component_create(plain, OHL_K_CPU16, "cpu16");
    int pscr = ohl_component_create(plain, OHL_K_SCREEN, "screen");
    OHL_EQ(ohl_screen_attach(pscr, pcpu), OHL_OK, "attach plain screen");
    OHL_EQ(ohl_cpu16_boot_embedded(pcpu), OHL_OK, "boot plain CPU16");
    OHL_EQ(ohl_cpu16_set_stdin(pcpu, "matmul\nexit\n"), OHL_OK, "set matmul stdin");
    OHL_EQ(ohl_cpu16_step(pcpu, 1000), OHL_OK, "run plain matmul");
    OHL_EQ(ohl_screen_text(pscr, screen, (int)sizeof(screen)) > 0, 1,
           "plain screen has output");
    OHL_CHECK(strstr(screen, "NPU4 not present") != NULL,
              "matmul reports missing NPU4");
    OHL_EQ(ohl_circuit_destroy(plain), OHL_OK, "destroy plain circuit");

    /* GPU4: 4-lane INT4 SIMT matmul + unified all-XPU circuit */
    Component *gpu = gpu4_create("gpu0");
    OHL_EQ((int)gpu->n_in, 20, "GPU4 input count");
    OHL_EQ((int)gpu->n_out, 17, "GPU4 output count");
    for (int i = 0; i < 4; i++) {
        uint16_t aw = 0, bw = 0;
        for (int k = 0; k < 4; k++) {
            aw |= (uint16_t)(((uint8_t)A[i][k] & 0xFu) << (k * 4));
            bw |= (uint16_t)(((uint8_t)B[i][k] & 0xFu) << (k * 4));
        }
        drive_word(gpu, bw);
        component_set_in(gpu, 16, SIG_1); gpu->clock(gpu);
        component_set_in(gpu, 16, SIG_0);
        drive_word(gpu, aw);
        component_set_in(gpu, 17, SIG_1); gpu->clock(gpu);
        component_set_in(gpu, 17, SIG_0);
    }
    component_set_in(gpu, 18, SIG_1); gpu->clock(gpu);
    component_set_in(gpu, 18, SIG_0);
    for (int r = 0; r < 4; r++) gpu->clock(gpu); /* 4 SIMT row cycles */
    OHL_EQ(gpu4_done(gpu), 1, "GPU4 done after exec");
    OHL_EQ(gpu4_matmul_cycles(gpu), 4, "GPU4 4 SIMT cycles");
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            uint16_t row = gpu4_read_row(gpu, r);
            int v = (int)((row >> (c * 4)) & 0xFu);
            if (v >= 8) v -= 16;
            OHL_EQ(v, ref[r][c], "GPU4 INT4 result matches C reference");
        }
    component_destroy(gpu);

    /* Signed INT4 output saturation matches RTL npu4.sv sat4 [-8,7] */
    const uint16_t sat_a[4] = { 0x0008, 0x0007, 0x0000, 0x0000 };
    const uint16_t sat_b[4] = { 0x0008, 0x0000, 0x0000, 0x0000 };
    Component *satn = npu4_create("satn");
    Component *satg = gpu4_create("satg");
    for (int i = 0; i < 4; i++) {
        npu4_load_w(satn, sat_b[i]); npu4_load_a(satn, sat_a[i]);
        gpu4_load_w(satg, sat_b[i]); gpu4_load_a(satg, sat_a[i]);
    }
    npu4_exec(satn); gpu4_exec(satg);
    OHL_EQ(npu4_read_row(satn, 0), 0x0007, "NPU4 saturates +64 to +7");
    OHL_EQ(npu4_read_row(satn, 1), 0x0008, "NPU4 saturates -56 to -8");
    OHL_EQ(gpu4_read_row(satg, 0), 0x0007, "GPU4 saturates +64 to +7");
    OHL_EQ(gpu4_read_row(satg, 1), 0x0008, "GPU4 saturates -56 to -8");
    component_destroy(satn); component_destroy(satg);

    /* Unified all-XPU circuit: CPU16 + SCREEN16 + NPU4 + GPU4 */
    int all = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(all, "cpu16_xpus"), OHL_OK, "load cpu16_xpus demo");
    OHL_EQ(ohl_circuit_count(all), 7, "all-XPU demo has 7 components (incl FPGA/TSU/QPU)");
    int acpu = ohl_find_component(all, "cpu16");
    int ascr = ohl_find_component(all, "screen");
    OHL_EQ(ohl_cpu16_boot_embedded(acpu), OHL_OK, "boot all-XPU CPU");
    OHL_EQ(ohl_cpu16_set_stdin(acpu, "matmul\ngpumatmul\nexit\n"), OHL_OK,
           "set NPU+GPU matmul stdin");
    OHL_EQ(ohl_cpu16_step(acpu, 1000), OHL_OK, "run all-XPU session");
    OHL_EQ(ohl_screen_text(ascr, screen, (int)sizeof(screen)) > 0, 1,
           "all-XPU screen output");
    OHL_CHECK(strstr(screen, "[INT4 NPU4 4x4 MATMUL]:\n2 0 1 1") != NULL,
              "NPU4 result on unified screen");
    OHL_CHECK(strstr(screen, "[GPU4 SIMT 4x4 MATMUL]:\n2 0 1 1") != NULL,
              "GPU4 result on unified screen");
    /* Disable both XPUs via mask -> guest reports missing devices */
    OHL_EQ(ohl_cpu16_power_on(acpu), OHL_OK, "power on for disabled-XPU test");
    OHL_EQ(ohl_cpu16_set_xpu_mask(acpu, 0), OHL_OK, "disable both XPUs");
    OHL_EQ(ohl_cpu16_set_stdin(acpu, "matmul\ngpumatmul\nexit\n"), OHL_OK,
           "set disabled-XPU stdin");
    OHL_EQ(ohl_cpu16_step(acpu, 1000), OHL_OK, "run disabled-XPU session");
    OHL_CHECK(ohl_screen_text(ascr, screen, (int)sizeof(screen)) > 0,
              "disabled-XPU screen output");
    OHL_CHECK(strstr(screen, "NPU4 not present") != NULL, "NPU4 disabled message");
    OHL_CHECK(strstr(screen, "GPU4 not present") != NULL, "GPU4 disabled message");
    OHL_EQ(ohl_circuit_destroy(all), OHL_OK, "destroy all-XPU circuit");
}
