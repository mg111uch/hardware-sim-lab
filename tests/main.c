#include "test.h"

unsigned long ohl_checks = 0;
unsigned long ohl_failures = 0;

void test_signals(void);
void test_gates(void);
void test_scheduler(void);
void test_alu(void);
void test_flipflop(void);
void test_api(void);
void test_stage1(void);
void test_stage2(void);
void test_stage3(void);
void test_npu(void);
void test_npu_tiled(void);
void test_gpu_tiled(void);
void test_gpu_gemm(void);
void test_fpga(void);
void test_fabric(void);
void test_tsu(void);
void test_qpu(void);
void test_tiny(void);
void test_tiny_accel(void);
void test_tiny_hw(void);
void test_tiny_gpu_hw(void);

int main(void)
{
    test_signals();
    test_gates();
    test_scheduler();
    test_alu();
    test_flipflop();
    test_api();
    test_stage1();
    test_stage2();
    test_stage3();
    test_npu();
    test_npu_tiled();
    test_gpu_tiled();
    test_gpu_gemm();
    test_fpga();
    test_fabric();
    test_tsu();
    test_qpu();
    test_tiny();
    test_tiny_accel();
    test_tiny_hw();
    test_tiny_gpu_hw();

    printf("OHL tests: %lu checks, %lu failures\n", ohl_checks, ohl_failures);
    return ohl_failures ? 1 : 0;
}
