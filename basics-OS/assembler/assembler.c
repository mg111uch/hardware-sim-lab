#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "../cpu/cpu.h"
#include "../memory/memory.h"
#include "../os_strings.h"

#define MAX_LABELS 128
#define SECTOR_WORDS 128

typedef struct { char name[32]; int addr; } Label;
static Label g_labels[MAX_LABELS];
static int g_nlabels = 0;

static int find_label(const char *name)
{
    for (int i = 0; i < g_nlabels; i++)
        if (strcmp(g_labels[i].name, name) == 0) return g_labels[i].addr;
    return -1;
}

static void add_label(const char *name, int addr)
{
    if (g_nlabels >= MAX_LABELS) return;
    for (int i = 0; i < g_nlabels; i++)
        if (strcmp(g_labels[i].name, name) == 0) {
            g_labels[i].addr = addr;
            return;
        }
    strncpy(g_labels[g_nlabels].name, name, 31);
    g_labels[g_nlabels].name[31] = '\0';
    g_labels[g_nlabels].addr = addr;
    g_nlabels++;
}

/* Strip comments and whitespace; returns pointer into clean buffer. */
static char *clean_line(const char *raw, char *out, size_t cap)
{
    strncpy(out, raw, cap - 1);
    out[cap - 1] = '\0';
    char *hash = strchr(out, '#');
    if (!hash) hash = strchr(out, ';');
    if (hash) *hash = '\0';
    char *s = out;
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static int resolve(const char *tok)
{
    if (isdigit((unsigned char)tok[0])) return atoi(tok);
    int addr = find_label(tok);
    return addr >= 0 ? addr : 0;
}

uint16_t assemble_line(const char *line)
{
    char buf[256];
    char *s = clean_line(line, buf, sizeof(buf));
    if (!*s) return 0xFFFF;

    char *colon = strchr(s, ':');
    if (colon) {
        *colon = '\0';
        memmove(s, colon + 1, strlen(colon + 1) + 1);
        while (*s && isspace((unsigned char)*s)) s++;
        if (!*s) return 0xFFFF;
    }

    char instr[16] = {0}, arg1[32] = {0};
    int val = 0;
    char *comma = strchr(s, ',');
    if (comma) {
        sscanf(s, "%15s %31[^,]", instr, arg1);
        char *op = comma + 1;
        while (*op && isspace((unsigned char)*op)) op++;
        val = isdigit((unsigned char)*op) ? atoi(op) : resolve(op);
    } else {
        sscanf(s, "%15s %31s", instr, arg1);
        val = resolve(arg1);
    }

    if (strcmp(instr, "HALT") == 0) return (OP_HALT << 12);
    if (strcmp(instr, "LOAD") == 0) return (OP_LOAD << 12) | ((arg1[1] - '0') << 8) | (val & 0xFF);
    if (strcmp(instr, "PRINT") == 0) return (OP_PRINT << 12) | ((arg1[1] - '0') << 8);
    if (strcmp(instr, "ADD") == 0) return (OP_ADD << 12) | ((arg1[1] - '0') << 8) | (val & 0xFF);
    if (strcmp(instr, "SUB") == 0) return (OP_SUB << 12) | ((arg1[1] - '0') << 8) | (val & 0xFF);
    if (strcmp(instr, "MUL") == 0) return (OP_MUL << 12) | ((arg1[1] - '0') << 8) | (val & 0xFF);
    if (strcmp(instr, "DIV") == 0) return (OP_DIV << 12) | ((arg1[1] - '0') << 8) | (val & 0xFF);
    if (strcmp(instr, "CMP") == 0) return (OP_CMP << 12) | ((arg1[1] - '0') << 8) | (val & 0xFF);
    if (strcmp(instr, "JZ") == 0) return (OP_JZ << 12) | (val & 0xFF);
    if (strcmp(instr, "JMP") == 0) return (OP_JMP << 12) | (val & 0xFF);
    if (strcmp(instr, "TRAP") == 0) return (OP_TRAP << 12) | (val & 0xFF);
    fprintf(stderr, "[ASSEMBLER] unknown instruction: %s\n", instr);
    return 0xFFFF;
}

/* Pass 1: collect all labels with their word addresses. */
static int scan_labels(const char *filename, int base_addr, uint16_t *buffer, int max_lines)
{
    FILE *fin = fopen(filename, "r");
    if (!fin) return -1;
    char raw[256], buf[256];
    int count = 0;
    while (fgets(raw, sizeof(raw), fin)) {
        char *s = clean_line(raw, buf, sizeof(buf));
        if (!*s) continue;
        char *colon = strchr(s, ':');
        if (colon) {
            *colon = '\0';
            add_label(s, base_addr + count);
            memmove(s, colon + 1, strlen(colon + 1) + 1);
            while (*s && isspace((unsigned char)*s)) s++;
            if (!*s) continue;
        }
        if (count < max_lines) {
            uint16_t w = assemble_line(s);
            if (w != 0xFFFF) count++;
        }
    }
    fclose(fin);
    (void)buffer;
    return count;
}

/* Pass 2: assemble with complete label table. */
static int read_assembly_file(const char *filename, uint16_t *buffer, int max_lines)
{
    FILE *fin = fopen(filename, "r");
    if (!fin) return -1;
    char raw[256];
    int count = 0;
    while (fgets(raw, sizeof(raw), fin) && count < max_lines) {
        uint16_t w = assemble_line(raw);
        if (w != 0xFFFF) buffer[count++] = w;
    }
    fclose(fin);
    return count;
}

void pack_filename(uint16_t *w1, uint16_t *w2, const char *name)
{
    char p[4] = {' ', ' ', ' ', ' '};
    for (int i = 0; i < 4 && name[i] != '\0'; i++) p[i] = name[i];
    *w1 = (p[0] << 8) | p[1];
    *w2 = (p[2] << 8) | p[3];
}

static void pack_strings(uint16_t *disk_image)
{
    int base = OHL_OS_STRING_BLOCK * DISK_BLOCK_WORDS;
    for (int id = 0; id < OHL_OS_STRING_COUNT; id++) {
        const char *text = OHL_OS_STRINGS[id];
        int off = base + id * OHL_OS_STRING_SLOT_WORDS;
        int slot = 0;
        while (*text && slot < OHL_OS_STRING_SLOT_WORDS - 1) {
            uint8_t hi = (uint8_t)*text++;
            uint8_t lo = *text ? (uint8_t)*text++ : 0;
            disk_image[off + slot++] = (uint16_t)((hi << 8) | lo);
        }
        disk_image[off + slot] = 0x0000;
    }
}

int main(int argc, char *argv[])
{
    const char *disk_filename = (argc > 1) ? argv[1] : "disk.img";
    uint16_t *disk_image = calloc(DISK_WORD_COUNT, sizeof(uint16_t));
    if (!disk_image) { fprintf(stderr, "Memory allocation failed\n"); return 1; }

    uint16_t sector0[SECTOR_WORDS], guest_code[OHL_OS_CODE_WORDS];
    memset(sector0, 0, sizeof(sector0));
    memset(guest_code, 0, sizeof(guest_code));
    int ksize = scan_labels("kernel.asm", 0, sector0, SECTOR_WORDS);
    if (ksize < 0) { fprintf(stderr, "Error reading kernel.asm\n"); return 1; }
    int gsize = scan_labels("guest_os.asm", 0, guest_code, OHL_OS_CODE_WORDS);
    if (gsize < 0) { fprintf(stderr, "Error reading guest_os.asm\n"); return 1; }
    if (gsize > OHL_OS_CODE_WORDS) {
        fprintf(stderr, "Guest OS too large: %d words (max %d)\n",
                gsize, OHL_OS_CODE_WORDS);
        return 1;
    }
    int shell_addr = find_label("SHELL");
    if (shell_addr < 0) { fprintf(stderr, "Missing SHELL label\n"); return 1; }

    ksize = read_assembly_file("kernel.asm", sector0, SECTOR_WORDS);
    gsize = read_assembly_file("guest_os.asm", guest_code, OHL_OS_CODE_WORDS);
    memcpy(disk_image, sector0, sizeof(sector0));
    memcpy(disk_image + OHL_OS_CODE_BLOCK * DISK_BLOCK_WORDS,
           guest_code, sizeof(guest_code));
    disk_image[SECTOR_WORDS - 1] = (uint16_t)shell_addr;

    uint16_t prog_buffer[128], txt_buffer[128];
    int prog_size = read_assembly_file("program.asm", prog_buffer, 128);
    int txt_size = read_assembly_file("hello_file.asm", txt_buffer, 128);
    if (prog_size < 0 || txt_size < 0) return 1;
    for (int i = 0; i < prog_size; i++) disk_image[256 + i] = prog_buffer[i];
    for (int i = 0; i < txt_size; i++) disk_image[384 + i] = txt_buffer[i];

    disk_image[128] = 3;
    int offset = 129;
    uint16_t w1, w2;
    pack_filename(&w1, &w2, "PROG");
    disk_image[offset++] = w1; disk_image[offset++] = w2;
    disk_image[offset++] = 2;  disk_image[offset++] = (uint16_t)prog_size;
    pack_filename(&w1, &w2, "TXT");
    disk_image[offset++] = w1; disk_image[offset++] = w2;
    disk_image[offset++] = 3;  disk_image[offset++] = (uint16_t)txt_size;
    pack_filename(&w1, &w2, "KERN");
    disk_image[offset++] = w1; disk_image[offset++] = w2;
    disk_image[offset++] = 0;  disk_image[offset++] = 24;

    pack_strings(disk_image);

    /* Block 15: demo 4x4 signed INT4 matrices for the NPU4 `matmul` command.
     * Each 16-bit word packs 4 nibbles (element j in bits 4*j). */
    static const uint16_t npu_matmul_data[8] = {
        0x0101, 0x1010, 0x0011, 0x1100,  /* A rows */
        0x1001, 0x0110, 0x0101, 0x1010,  /* B rows */
    };
    for (int i = 0; i < 8; i++) disk_image[1920 + i] = npu_matmul_data[i];

    FILE *fout = fopen(disk_filename, "wb");
    if (!fout) { perror("Cannot create disk image"); free(disk_image); return 1; }
    if (fwrite(disk_image, sizeof(uint16_t), DISK_WORD_COUNT, fout) != DISK_WORD_COUNT) {
        fprintf(stderr, "Error writing disk image\n"); fclose(fout); free(disk_image); return 1;
    }
    fclose(fout);
    free(disk_image);
    printf("[ASSEMBLER]: Created Stage 4 guest-OS disk image (kernel %d + guest %d words, SHELL=%d)\n",
           ksize, gsize, shell_addr);
    return 0;
}
