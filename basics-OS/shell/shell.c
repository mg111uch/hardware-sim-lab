#include "shell.h"

#include "../filesystem/filesystem.h"
#include "../traps/traps.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

void shell_loop(VM *vm, const char *disk_filename) {
    char line[128];

    while (vm->running) {
        printf("\nos> ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) {
            vm->running = false;
            break;
        }

        // Remove newline
        line[strcspn(line, "\r\n")] = '\0';

        // Modern shell convention: commands are case-sensitive lowercase only

        char command[16] = {0};
        char filename[16] = {0};
        char extra[16] = {0};

        int args = sscanf(line, "%15s %15s %15s",
                          command, filename, extra);

        if (args <= 0)
            continue;

        if (args == 3) {
            printf("Usage: COMMAND [FILENAME]\n");
            continue;
        }

        if (strcmp(command, "help") == 0) {
            printf("\nAvailable commands:\n");
            printf("  HELP          Show commands\n");
            printf("  LS            List files\n");
            printf("  RUN filename  Execute program\n");
            printf("  CAT filename  Display file as hex\n");
            printf("  EXIT          Shutdown OS\n");
        }

        else if (strcmp(command, "ls") == 0) {
            if (args != 1) {
                printf("Usage: LS\n");
                continue;
            }
            fs_list_files(disk_filename);
        }

        else if (strcmp(command, "cat") == 0) {
            if (args != 2) {
                printf("Usage: CAT filename\n");
                continue;
            }

            uint16_t buffer[128];
            uint16_t size = 0;

            if (fs_read_file(disk_filename, filename,
                             buffer, &size)) {
                printf("\n[HEX DUMP: %s]\n", filename);

                for (int i = 0; i < size; i++) {
                    printf("%04X ", buffer[i]);

                    if ((i + 1) % 8 == 0)
                        printf("\n");
                }

                printf("\n");
            } else {
                printf("File not found: %s\n", filename);
            }
        }

        else if (strcmp(command, "run") == 0) {
            if (args != 2) {
                printf("Usage: RUN filename\n");
                continue;
            }

            uint16_t buffer[128];
            uint16_t size = 0;

            if (!fs_read_file(disk_filename, filename,
                              buffer, &size)) {
                printf("File not found: %s\n", filename);
                continue;
            }

            if (size == 0 || size > 128) {
                printf("Invalid program size.\n");
                continue;
            }

            // Temporarily execute in memory region 128-255.
            for (int i = 0; i < 128; i++)
                vm->memory[128 + i] = 0;

            for (int i = 0; i < size; i++)
                vm->memory[128 + i] = buffer[i];

            uint16_t saved_pc = vm->pc;
            bool saved_process = vm->process_running;

            vm->pc = 128;
            vm->process_running = true;

            while (vm->running && vm->process_running) {
                if (vm->pc < 128 || vm->pc >= 256) {
                    printf("\n[VM ERROR]: Program PC out of bounds\n");
                    vm->process_running = false;
                    break;
                }

                uint16_t instruction = vm->memory[vm->pc++];

                uint8_t opcode = (instruction >> 12) & 0x0F;
                uint8_t reg = (instruction >> 8) & 0x03;
                uint16_t val = instruction & 0xFF;

                switch (opcode) {
                    case OP_HALT:
                        vm->process_running = false;
                        break;

                    case OP_LOAD:
                        vm->registers[reg] = val;
                        break;

                    case OP_PRINT:
                        printf("R%d = %d\n",
                               reg, vm->registers[reg]);
                        break;

                    case OP_ADD:
                        vm->registers[reg] += val;
                        break;

                    case OP_SUB:
                        vm->registers[reg] -= val;
                        break;

                    case OP_MUL:
                        vm->registers[reg] *= val;
                        break;

                    case OP_DIV:
                        if (val != 0)
                            vm->registers[reg] /= val;
                        break;

                    case OP_CMP:
                        vm->zero_flag =
                            (vm->registers[reg] == val);
                        break;

                    case OP_JZ:
                        if (vm->zero_flag)
                            vm->pc = val;
                        break;

                    case OP_JMP:
                        vm->pc = val;
                        break;

                    case OP_TRAP:
                        if (val == TRAP_EXIT)
                            vm->process_running = false;
                        else
                            handle_trap(vm, (uint8_t)val,
                                        disk_filename);
                        break;

                    default:
                        printf("Unknown opcode: %u\n", opcode);
                        vm->process_running = false;
                        break;
                }
            }

            vm->pc = saved_pc;
            vm->process_running = saved_process;
        }

        else if (strcmp(command, "exit") == 0) {
            if (args != 1) {
                printf("Usage: EXIT\n");
                continue;
            }

            printf("Shutting down MCS...\n");
            vm->running = false;
        }

        else {
            printf("Unknown command: %s\n", command);
            printf("Type help for available commands.\n");
        }
    }
}
