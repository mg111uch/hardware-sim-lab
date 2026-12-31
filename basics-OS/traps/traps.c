/* Stage 4 BIOS: low-level device primitives only.
 * The OS kernel, shell, filesystem traversal, command parsing, and disk I/O
 * decisions live in guest OHL-16 assembly (kernel.asm + guest_os.asm) on
 * disk.img; this file only implements memory-mapped device traps. */
#include "traps.h"

#include "../cpu/cpu.h"
#include "../memory/memory.h"
#include "../os_strings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t read_disk_word(const char *disk_filename, int index)
{
    FILE *f = fopen(disk_filename, "rb");
    if (!f) return 0;
    uint16_t word = 0;
    if (fseek(f, (long)index * 2, SEEK_SET) == 0 &&
        fread(&word, sizeof(word), 1, f) != 1) word = 0;
    fclose(f);
    return word;
}

static void put_hex(uint16_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    putchar(hex[(v >> 12) & 0xF]);
    putchar(hex[(v >> 8) & 0xF]);
    putchar(hex[(v >> 4) & 0xF]);
    putchar(hex[v & 0xF]);
}

/* Guest OS code may occupy RAM 128..255; LOAD_FILE saves that bank here and
 * RUN_CHILD restores it after the user program finishes. */
static uint16_t g_guest_bank[128];

/* Software mirror of OHL NPU4 (2x2 INT4 MAC array) for the reference VM. */
static int g_xpu_mode = 0; /* 0 = NPU4, 1 = GPU4 (guest-selected target) */
static int8_t  g_npu_w[4][4], g_npu_a[4][4];
static int16_t g_npu_c[4][4];
static int8_t  g_gpu_w[4][4], g_gpu_a[4][4];
static int16_t g_gpu_c[4][4];

static int8_t npu_nib(uint16_t w, int k)
{
    int v = (w >> (k * 4)) & 0xF;
    return (int8_t)(v >= 8 ? v - 16 : v);
}
static uint16_t npu_pack(const int16_t v[4])
{
    uint16_t w = 0;
    for (int k = 0; k < 4; k++) w |= (uint16_t)(((uint8_t)v[k] & 0xF) << (k * 4));
    return w;
}
static void npu_exec(void)
{
    for (int bi = 0; bi < 2; bi++)
        for (int bj = 0; bj < 2; bj++)
            for (int i = 0; i < 2; i++)
                for (int j = 0; j < 2; j++) {
                    int r = bi * 2 + i, c = bj * 2 + j, acc = 0;
                    for (int k = 0; k < 4; k++) acc += (int)g_npu_a[r][k] * (int)g_npu_w[k][c];
                    g_npu_c[r][c] = (int16_t)acc;
                }
}

static void run_child(VM *vm, const char *disk_filename)
{
    uint16_t saved_pc = vm->pc;
    bool saved_proc = vm->process_running;
    vm->pc = 128;
    vm->process_running = true;
    while (vm->running && vm->process_running) {
        if (vm->pc < 128 || vm->pc >= 256) {
            vm->process_running = false;
            break;
        }
        vm->instructions++;
        vm->cycles++;
        uint16_t instr = vm->memory[vm->pc++];
        uint8_t opcode = (instr >> 12) & 0x0F;
        uint8_t reg = (instr >> 8) & 0x03;
        uint16_t val = instr & 0xFF;
        switch (opcode) {
        case OP_HALT: vm->process_running = false; break;
        case OP_LOAD: vm->registers[reg] = val; break;
        case OP_PRINT: printf("R%d = %d\n", reg, vm->registers[reg]); break;
        case OP_ADD:  vm->registers[reg] += val; break;
        case OP_SUB:  vm->registers[reg] -= val; break;
        case OP_MUL:  vm->registers[reg] *= val; break;
        case OP_DIV:  if (val) vm->registers[reg] /= val; break;
        case OP_CMP:  vm->zero_flag = (vm->registers[reg] == val); break;
        case OP_JZ:   if (vm->zero_flag) vm->pc = val; break;
        case OP_JMP:  vm->pc = val; break;
        case OP_TRAP:
            if (val == 0) vm->process_running = false;
            else handle_trap(vm, (uint8_t)val, disk_filename);
            break;
        default: vm->process_running = false; break;
        }
    }
    memcpy(&vm->memory[128], g_guest_bank, sizeof(g_guest_bank));
    vm->pc = saved_pc;
    vm->process_running = saved_proc;
    fflush(stdout);
}

void handle_trap(VM *vm, uint8_t code, const char *disk_filename)
{
    switch (code) {
    case 0: /* POWER_OFF / child exit */
        if (vm->process_running) vm->process_running = false;
        else vm->running = false;
        break;
    case 1: /* legacy PRINT_CHAR (TXT program) */
    case 8: /* BIOS PUT_CHAR: R0 -> display */
        putchar((char)(vm->registers[0] & 0xFF));
        fflush(stdout);
        break;
    case 2: /* legacy READ_CHAR line */
    case 9: /* BIOS GET_CHAR: keyboard -> R0 */
        {
        int ch = getchar();
        /* Case-sensitive input: commands must be typed in lowercase */
        vm->registers[0] = (ch == EOF) ? 0 : (uint16_t)ch;
        }
        break;
    case 3: /* BIOS RET: pop guest CALL return address */
        if (vm->call_sp > 0) { vm->pc = vm->call_stack[--vm->call_sp]; }
        else { vm->running = false; }
        break;
    case 7: { /* BIOS LOAD_GUEST_OS: load guest code from disk blocks 12..13 into RAM 0..255 */
        int base = OHL_OS_CODE_BLOCK * DISK_BLOCK_WORDS;
        uint16_t entry = read_disk_word(disk_filename, 127); /* guest SHELL offset */
        for (int i = 0; i < 256; i++)
            vm->memory[i] = read_disk_word(disk_filename, base + i);
        vm->pc = entry;
        break;
    }
    case 15: /* BIOS CALL: push return PC, jump to address in R0 */
        if (vm->call_sp < 32) { vm->call_stack[vm->call_sp++] = vm->pc; }
        vm->pc = vm->registers[0];
        break;
    case 10: { /* BIOS PUT_STR: R1 = string id, text streamed from disk block 4 */
        int base = OHL_OS_STRING_BLOCK * DISK_BLOCK_WORDS +
                   (vm->registers[1] & 0xFF) * OHL_OS_STRING_SLOT_WORDS;
        for (int slot = 0; slot < OHL_OS_STRING_SLOT_WORDS; slot++) {
            uint16_t w = read_disk_word(disk_filename, base + slot);
            char hi = (char)(w >> 8), lo = (char)(w & 0xFF);
            if (!hi && !lo) break;
            putchar(hi);
            if (!lo) break;
            putchar(lo);
        }
        fflush(stdout);
        break;
    }
    case 11: { /* BIOS DISK_READ: R1=block, R2=offset -> R0 */
        int index = (int)(vm->registers[1] & 0x0F) * DISK_BLOCK_WORDS +
                    (vm->registers[2] & 0x7F);
        vm->registers[0] = read_disk_word(disk_filename, index);
        break;
    }
    case 12: { /* BIOS LOAD_FILE: R3=directory index -> RAM 128..255, R0=size */
        int entry = 129 + 4 * (int)(vm->registers[3] & 0x03);
        uint16_t block = read_disk_word(disk_filename, entry + 2);
        uint16_t size  = read_disk_word(disk_filename, entry + 3);
        memcpy(g_guest_bank, &vm->memory[128], sizeof(g_guest_bank));
        for (int i = 0; i < 128; i++) vm->memory[128 + i] = 0;
        if (size <= 128) {
            for (int i = 0; i < size; i++)
                vm->memory[128 + i] = read_disk_word(disk_filename,
                    (int)block * DISK_BLOCK_WORDS + i);
        }
        vm->registers[0] = size;
        run_child(vm, disk_filename); /* executes child, restores guest bank */
        break;
    }
    case 13: /* BIOS RUN_CHILD (legacy) */
        run_child(vm, disk_filename);
        break;
    case 14: /* BIOS PUT_HEX: R0 -> 4 hex digits */
        put_hex(vm->registers[0]);
        fflush(stdout);
        break;
    case 16: /* BIOS PUT_DEC: R0 -> unsigned decimal */
        printf("%u", (unsigned)vm->registers[0]);
        fflush(stdout);
        break;
    case 17: /* BIOS PUT_WORD_CHARS: packed 2 ASCII chars in R0 (trim pad space) */
        putchar((char)(vm->registers[0] >> 8));
        if ((char)(vm->registers[0] & 0xFF) != ' ')
            putchar((char)(vm->registers[0] & 0xFF));
        fflush(stdout);
        break;
    case 18: /* BIOS XPU_LOAD_W: R1=block, R2=offset, target from mode */
    case 19: { /* BIOS XPU_LOAD_A */
        static int wrow = 0, arow = 0, gwrow = 0, garow = 0;
        int is_gpu = g_xpu_mode & 1;
        int idx = (int)((vm->registers[1] & 0xF) * DISK_BLOCK_WORDS +
                        (vm->registers[2] & 0x7F));
        uint16_t word = read_disk_word(disk_filename, idx);
        int load_w = (code == 18);
        int r = is_gpu ? (load_w ? gwrow++ : garow++) : (load_w ? wrow++ : arow++);
        if (r < 4)
            for (int k = 0; k < 4; k++) {
                if (is_gpu) {
                    if (load_w) g_gpu_w[r][k] = npu_nib(word, k);
                    else        g_gpu_a[r][k] = npu_nib(word, k);
                } else {
                    if (load_w) g_npu_w[r][k] = npu_nib(word, k);
                    else        g_npu_a[r][k] = npu_nib(word, k);
                }
            }
        break;
    }
    case 20: /* BIOS XPU_EXEC: route to selected software mirror */
        if (g_xpu_mode & 1) {
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) {
                    int acc = 0;
                    for (int k = 0; k < 4; k++)
                        acc += (int)g_gpu_a[r][k] * (int)g_gpu_w[k][c];
                    g_gpu_c[r][c] = (int16_t)acc;
                }
        } else npu_exec();
        vm->registers[1] = 0;
        break;
    case 21: /* BIOS XPU_READ: R3 = row -> packed result word in R0 */
        vm->registers[0] = npu_pack((g_xpu_mode & 1)
            ? g_gpu_c[vm->registers[3] & 3] : g_npu_c[vm->registers[3] & 3]);
        break;
    case 27: /* BIOS XPU_SET_MODE: R0 = 0 (NPU4) or 1 (GPU4) */
        g_xpu_mode = (int)(vm->registers[0] & 1);
        break;
    case 28: /* BIOS FPGA_RUN: reference VM has no FPGA fabric */
        printf("FPGA not present\n");
        fflush(stdout);
        vm->registers[0] = 0;
        vm->registers[1] = 1;
        break;
    case 30: { /* BIOS PUT_XPU_HEADER: disk string 26 (NPU) or 28 (GPU) */
        int base = OHL_OS_STRING_BLOCK * DISK_BLOCK_WORDS +
                   ((g_xpu_mode & 1) ? 28 : 26) * OHL_OS_STRING_SLOT_WORDS;
        for (int slot = 0; slot < OHL_OS_STRING_SLOT_WORDS; slot++) {
            uint16_t w = read_disk_word(disk_filename, base + slot);
            char hi = (char)(w >> 8), lo = (char)(w & 0xFF);
            if (!hi && !lo) break;
            putchar(hi);
            if (!lo) break;
            putchar(lo);
        }
        fflush(stdout);
        break;
    }
    case 22: { /* BIOS PUT_NPU_ROW: 4 signed INT4 nibbles */
        uint16_t w = vm->registers[0];
        for (int k = 0; k < 4; k++) {
            int v = (w >> (k * 4)) & 0xF;
            if (v >= 8) v -= 16;
            if (k) putchar(' ');
            printf("%d", v);
        }
        putchar('\n');
        fflush(stdout);
        break;
    }
    default:
        printf("\n[BIOS ERROR]: Unknown trap code %u\n", (unsigned)code);
        vm->running = false;
        break;
    }
}
