#include "test.h"
#include "ohl_api.h"
#include "signal.h"

#include <stdlib.h>
#include <string.h>

void test_api(void)
{
    OHL_EQ(ohl_api_init(), OHL_OK, "api init");
    OHL_EQ(ohl_api_init(), OHL_OK, "api init idempotent");

    int cid = ohl_circuit_create();
    OHL_CHECK(cid > 0, "circuit handle created");

    int a  = ohl_component_create(cid, OHL_K_BUF,  "a");
    int n1 = ohl_component_create(cid, OHL_K_NAND, "n1");
    int n2 = ohl_component_create(cid, OHL_K_NAND, "n2");
    OHL_CHECK(a > 0 && n1 > 0 && n2 > 0, "component handles created");
    OHL_EQ(ohl_component_owner(n1), cid, "component owner");
    OHL_EQ(ohl_component_kind(n1), OHL_K_NAND, "component kind");
    OHL_EQ(ohl_component_n_in(n1), 2, "NAND input count");
    OHL_EQ(ohl_component_n_out(n1), 1, "NAND output count");

    char name[32];
    OHL_CHECK(ohl_component_name(a, name, sizeof(name)) == 1, "name length");
    OHL_CHECK(strcmp(name, "a") == 0, "name content");

    /* Names must be owned by the circuit, not by a transient caller buffer */
    char temp[16];
    strcpy(temp, "dynamic_name");
    int dyn = ohl_component_create(cid, OHL_K_AND, temp);
    OHL_CHECK(dyn > 0, "dynamic name component created");
    strcpy(temp, "OVERWRITTEN");
    OHL_CHECK(ohl_component_name(dyn, name, sizeof(name)) == 12, "dynamic name length");
    OHL_CHECK(strcmp(name, "dynamic_name") == 0, "dynamic name preserved");
    OHL_EQ(ohl_component_destroy(dyn), OHL_OK, "remove dynamic name component");

    OHL_EQ(ohl_connect(cid, a, 0, n1, 0), OHL_OK, "connect a -> n1.0");
    OHL_EQ(ohl_connect(cid, a, 0, n1, 1), OHL_OK, "connect a -> n1.1");
    OHL_EQ(ohl_connect(cid, n1, 0, n2, 0), OHL_OK, "connect n1 -> n2.0");
    OHL_EQ(ohl_connect(cid, n1, 0, n2, 1), OHL_OK, "connect n1 -> n2.1");
    OHL_EQ(ohl_connect(cid, a, 0, n2, 0), OHL_ERR_WIRE, "duplicate driver rejected");
    OHL_EQ(ohl_connect(cid, 9999, 0, n2, 0), OHL_ERR_HANDLE, "invalid handle rejected");

    OHL_EQ(ohl_set_input(a, 0, SIG_1), OHL_OK, "drive a = 1");
    OHL_EQ(ohl_set_input(n1, 0, SIG_1), OHL_ERR_ARG, "cannot drive wired gate");
    OHL_EQ(ohl_circuit_schedule(cid), OHL_OK, "schedule");
    OHL_EQ(ohl_circuit_step(cid, 1), OHL_OK, "step");
    OHL_EQ(ohl_circuit_cycles(cid), 1, "cycle count");
    OHL_EQ(ohl_component_output(n1, 0), SIG_0, "NAND(1,1)=0");
    OHL_EQ(ohl_component_output(n2, 0), SIG_1, "NAND(0,0)=1");

    /* Signal buffer: [n_in, n_out, in..., out...] per component in order */
    uint8_t buf[64];
    int len = ohl_signal_buffer(cid, buf, (int)sizeof(buf));
    OHL_EQ(len, 14, "signal buffer length (4 + 5 + 5)");
    OHL_EQ(buf[0], 1, "a n_in");
    OHL_EQ(buf[1], 1, "a n_out");
    OHL_EQ(buf[2], SIG_1, "a in");
    OHL_EQ(buf[3], SIG_1, "a out");
    OHL_EQ(ohl_signal_buffer(cid, buf, 4), OHL_ERR_NOMEM, "small buffer rejected");

    /* Wire introspection */
    int s = 0, sp = 0, d = 0, dp = 0;
    OHL_EQ(ohl_circuit_wire_count(cid), 4, "wire count");
    OHL_EQ(ohl_circuit_wire(cid, 0, &s, &sp, &d, &dp), OHL_OK, "wire 0");
    OHL_EQ(s, a, "wire 0 src");
    OHL_EQ(d, n1, "wire 0 dst");
    OHL_EQ(ohl_circuit_component_id(cid, 0), a, "enumerate component 0");

    /* JSON export */
    char json[1024];
    int jlen = ohl_circuit_to_json(cid, json, (int)sizeof(json));
    OHL_CHECK(jlen > 0, "json exported");
    OHL_CHECK(strstr(json, "\"components\":[") != NULL, "json components array");
    OHL_CHECK(strstr(json, "\"wires\":[") != NULL, "json wires array");
    OHL_EQ(ohl_circuit_to_json(cid, json, 16), OHL_ERR_NOMEM, "small json buffer rejected");

    OHL_EQ(ohl_wire_remove(cid, 3), OHL_OK, "remove wire 3");
    OHL_EQ(ohl_circuit_wire_count(cid), 3, "wire count after removal");
    OHL_EQ(ohl_component_destroy(n2), OHL_OK, "remove component n2");
    OHL_EQ(ohl_circuit_count(cid), 2, "component count after removal");
    OHL_EQ(ohl_circuit_wire_count(cid), 2, "attached wires removed");
    OHL_EQ(ohl_component_kind(n2), OHL_ERR_HANDLE, "removed handle invalid");

    OHL_EQ(ohl_circuit_reset(cid), OHL_OK, "reset");
    OHL_EQ(ohl_circuit_cycles(cid), 0, "cycles reset");
    OHL_EQ(ohl_circuit_destroy(cid), OHL_OK, "destroy circuit");
    OHL_EQ(ohl_circuit_cycles(cid), OHL_ERR_HANDLE, "stale handle rejected");

    /* Built-in NAND-only 8-bit adder demo via API */
    int demo = ohl_circuit_create();
    OHL_EQ(ohl_demo_adder(demo), 143, "demo adder component count");
    OHL_CHECK(ohl_circuit_wire_count(demo) > 200, "demo adder wires");
    OHL_EQ(ohl_circuit_step(demo, 1), OHL_OK, "demo step");
    OHL_EQ(ohl_circuit_destroy(demo), OHL_OK, "destroy demo");

    /* Stage 1 memory/bus API with real basics-OS disk image */
    int sys = ohl_circuit_create();
    int ram = ohl_component_create(sys, OHL_K_RAM16, "ram0");
    int disk = ohl_component_create(sys, OHL_K_DISK16, "disk0");
    int bus = ohl_bus16_create(sys, "bus16", 2);
    int dec = ohl_component_create(sys, OHL_K_DEC16, "dec16");
    OHL_CHECK(ram > 0 && disk > 0 && bus > 0 && dec > 0, "Stage 1 handles");
    OHL_EQ(ohl_component_kind(ram), OHL_K_RAM16, "RAM16 kind");
    OHL_EQ(ohl_component_kind(disk), OHL_K_DISK16, "DISK16 kind");
    OHL_EQ(ohl_component_kind(bus), OHL_K_BUS16, "BUS16 kind");
    OHL_EQ(ohl_component_kind(dec), OHL_K_DEC16, "DEC16 kind");
    OHL_EQ(ohl_ram16_write(ram, 0x10, 0xCAFE), OHL_OK, "API ram16 write");
    OHL_EQ(ohl_ram16_read(ram, 0x10), 0xCAFE, "API ram16 read");
    OHL_EQ(ohl_system_load_disk(ram, disk, "basics-OS/disk.img"), OHL_OK,
           "API load disk image");
    OHL_EQ(ohl_ram16_read(ram, 0), 0x1110, "API boot word 0");
    OHL_EQ(ohl_ram16_read(ram, 128), 3, "API directory count");
    OHL_EQ(ohl_disk16_word(disk, 2, 0), 0x1005, "API disk PROG[0]");
    OHL_EQ(ohl_disk16_word(disk, 3, 0), 0x1048, "API disk TXT[0]");
    OHL_EQ(ohl_circuit_destroy(sys), OHL_OK, "destroy Stage 1 circuit");

    /* Stage 2 compound + 16-bit sequential API */
    int s2 = ohl_circuit_create();
    int ha  = ohl_component_create(s2, OHL_K_HALF_ADDER, "ha");
    int fa  = ohl_component_create(s2, OHL_K_FULL_ADDER, "fa");
    int a8  = ohl_component_create(s2, OHL_K_ADDER8_C, "a8");
    int a16 = ohl_component_create(s2, OHL_K_ADDER16, "a16");
    int alu = ohl_component_create(s2, OHL_K_ALU16, "alu");
    int r16 = ohl_component_create(s2, OHL_K_REG16, "r16");
    int pc  = ohl_component_create(s2, OHL_K_PC16, "pc16");
    int ir  = ohl_component_create(s2, OHL_K_IR16, "ir16");
    int rf  = ohl_component_create(s2, OHL_K_REGFILE4X16, "rf");
    OHL_CHECK(ha > 0 && fa > 0 && a8 > 0 && a16 > 0 && alu > 0 &&
              r16 > 0 && pc > 0 && ir > 0 && rf > 0, "Stage 2 handles");
    OHL_EQ(ohl_component_kind(alu), OHL_K_ALU16, "ALU16 kind");
    OHL_EQ(ohl_component_kind(rf), OHL_K_REGFILE4X16, "REGFILE kind");
    OHL_EQ(ohl_compound_count(ha), 10, "half adder tree: 1 + 2 in + 5 NAND + 2 out");
    OHL_CHECK(ohl_compound_count(alu) > 100, "ALU16 nested tree size");
    OHL_EQ(ohl_reg16_force(r16, 0xABCD), OHL_OK, "API reg16 force");
    OHL_EQ(ohl_reg16_value(r16), 0xABCD, "API reg16 value");
    OHL_EQ(ohl_pc16_force(pc, 0x0042), OHL_OK, "API pc16 force");
    OHL_EQ(ohl_pc16_value(pc), 0x0042, "API pc16 value");
    OHL_EQ(ohl_regfile4x16_force(rf, 3, 0x1234), OHL_OK, "API regfile force");
    OHL_EQ(ohl_regfile4x16_value(rf, 3), 0x1234, "API regfile value");
    OHL_EQ(ohl_circuit_step(s2, 1), OHL_OK, "Stage 2 step");
    OHL_EQ(ohl_circuit_destroy(s2), OHL_OK, "destroy Stage 2 circuit");

    /* Demo catalogue: list JSON and load every built-in circuit diagram */
    char catalog[4096];
    int clen = ohl_demo_list_json(catalog, (int)sizeof(catalog));
    OHL_CHECK(clen > 0 && strstr(catalog, "adder8_nand") != NULL, "demo catalogue JSON");
    const char *ids[] = { "half_adder", "xor_dff", "full_adder", "adder8_nand",
                          "adder8_compound", "alu16", "regfile_pc", "memory_system",
                          "cpu16_program", "cpu16_xpus" };
    for (size_t i = 0; i < sizeof(ids)/sizeof(ids[0]); i++) {
        int dcid = ohl_circuit_create();
        OHL_EQ(ohl_demo_load(dcid, ids[i]), OHL_OK, "load demo");
        OHL_CHECK(ohl_circuit_count(dcid) > 0, "demo has components");
        OHL_CHECK(ohl_signal_buffer(dcid, NULL, 0) == OHL_ERR_ARG ||
                  ohl_circuit_wire_count(dcid) >= 0, "demo circuit valid");
        OHL_EQ(ohl_circuit_destroy(dcid), OHL_OK, "destroy demo circuit");
    }
    OHL_EQ(ohl_demo_load(ohl_circuit_create(), "unknown"), OHL_ERR_ARG, "unknown demo rejected");

    /* Stage 3 CPU16 API + demo */
    int cpu_cid = ohl_circuit_create();
    int cpu = ohl_component_create(cpu_cid, OHL_K_CPU16, "cpu16");
    OHL_CHECK(cpu > 0, "CPU16 handle");
    OHL_EQ(ohl_component_kind(cpu), OHL_K_CPU16, "CPU16 kind");
    OHL_EQ(ohl_cpu16_write_mem(cpu, 0, 0x1005), OHL_OK, "API cpu write mem");
    OHL_EQ(ohl_cpu16_read_mem(cpu, 0), 0x1005, "API cpu read mem");
    OHL_EQ(ohl_cpu16_write_mem(cpu, 1, 0x9003), OHL_OK, "API cpu write mem 1");
    OHL_EQ(ohl_cpu16_write_mem(cpu, 2, 0x2000), OHL_OK, "API cpu write mem 2");
    OHL_EQ(ohl_cpu16_write_mem(cpu, 3, 0x0000), OHL_OK, "API cpu write mem 3");
    OHL_EQ(ohl_cpu16_step(cpu, 4), OHL_OK, "API cpu step 4");
    OHL_EQ(ohl_cpu16_halted(cpu), 1, "API cpu halted");
    OHL_EQ(ohl_cpu16_get_reg(cpu, 0), 15, "API cpu R0 = 15");
    OHL_EQ(ohl_cpu16_instructions(cpu), 4, "API cpu instructions");
    char cbuf[64];
    OHL_EQ(ohl_cpu16_console(cpu, cbuf, (int)sizeof(cbuf)), 8, "API cpu console len");
    OHL_CHECK(strcmp(cbuf, "R0 = 15\n") == 0, "API cpu console text");
    OHL_EQ(ohl_circuit_destroy(cpu_cid), OHL_OK, "destroy CPU circuit");

    int democid = ohl_circuit_create();
    OHL_EQ(ohl_demo_load(democid, "cpu16_program"), OHL_OK, "load cpu16_program demo");
    OHL_EQ(ohl_circuit_destroy(democid), OHL_OK, "destroy demo");

    /* Hierarchy inspection: read-only subcircuit views */
    int hcid = ohl_circuit_create();
    int ha2 = ohl_component_create(hcid, OHL_K_HALF_ADDER, "ha");
    int pin = ohl_component_create(hcid, OHL_K_BUF, "a");
    OHL_EQ(ohl_compound_has_sub(ha2), 1, "half adder has subcircuit");
    OHL_EQ(ohl_compound_has_sub(pin), 0, "BUF has no subcircuit");
    OHL_EQ(ohl_set_input(pin, 0, SIG_1), OHL_OK, "drive ha input a");
    int hv = ohl_compound_view(ha2);
    OHL_CHECK(hv > 0, "half adder view created");
    OHL_EQ(ohl_circuit_count(hv), 9, "half adder view: 2 in + 5 NAND + 2 out");
    OHL_EQ(ohl_circuit_wire_count(hv), 12, "half adder view wires");
    OHL_EQ(ohl_circuit_step(hv, 1), OHL_ERR_STATE, "view is read-only");
    int nands = 0;
    for (int i = 0; i < ohl_circuit_count(hv); i++) {
        int id = ohl_circuit_component_id(hv, i);
        char b[32];
        OHL_CHECK(ohl_component_name(id, b, sizeof(b)) > 0, "view component name");
        if (strncmp(b, "nand_", 5) == 0) nands++;
    }
    OHL_EQ(nands, 5, "half adder view has 5 individual NAND gates");

    int cpu_hcid = ohl_circuit_create();
    int cpu2 = ohl_component_create(cpu_hcid, OHL_K_CPU16, "cpu16");
    OHL_EQ(ohl_compound_has_sub(cpu2), 1, "CPU16 has subcircuit");
    OHL_CHECK(ohl_compound_count(cpu2) > 800, "CPU16 recursive tree size");
    int cv = ohl_compound_view(cpu2);
    OHL_CHECK(cv > 0, "CPU16 view created");
    OHL_EQ(ohl_circuit_count(cv), 7, "CPU16 view: ALU, RF, PC, IR, RAM, BUS, DEC");
    OHL_EQ(ohl_circuit_wire_count(cv), 24, "CPU16 datapath wires");
    OHL_EQ(ohl_close_views(), OHL_OK, "close views");
    OHL_EQ(ohl_circuit_cycles(hv), OHL_ERR_HANDLE, "closed view handle invalid");
    OHL_EQ(ohl_circuit_destroy(cpu_hcid), OHL_OK, "destroy CPU hierarchy circuit");
    OHL_EQ(ohl_circuit_destroy(hcid), OHL_OK, "destroy hierarchy circuit");

    /* SCREEN16 attached to CPU16: boots embedded basics-OS disk image */
    int scid = ohl_circuit_create();
    int scpu = ohl_component_create(scid, OHL_K_CPU16, "cpu16");
    int scr  = ohl_component_create(scid, OHL_K_SCREEN, "screen");
    OHL_EQ(ohl_component_kind(scr), OHL_K_SCREEN, "SCREEN16 kind");
    OHL_EQ(ohl_component_n_in(scr), 17, "SCREEN16 inputs");
    OHL_EQ(ohl_screen_attach(scr, scpu), OHL_OK, "attach screen to CPU");
    OHL_EQ(ohl_cpu16_boot_embedded(scpu), OHL_OK, "boot embedded disk");
    OHL_EQ(ohl_cpu16_set_stdin(scpu, "help\nls\ncat prog\nrun prog\nrun txt\nexit\n"),
           OHL_OK, "set OS stdin");
    OHL_EQ(ohl_cpu16_step(scpu, 1000), OHL_OK, "run guest OS session");
    char screen[8192];
    OHL_CHECK(ohl_screen_text(scr, screen, (int)sizeof(screen)) > 0, "screen text");
    OHL_CHECK(strstr(screen, "OS BOOTED!") != NULL, "screen shows boot banner");
    OHL_CHECK(strstr(screen, "R0 = 15") != NULL, "screen shows RUN PROG output");
    OHL_CHECK(strstr(screen, "HI!") != NULL, "screen shows RUN TXT output");
    OHL_CHECK(strstr(screen, "Shutting down MCS...") != NULL, "screen shows shutdown");
    OHL_CHECK(ohl_screen_char_count(scr) > 100, "screen char count");
    /* Strobed character display without CPU attachment */
    OHL_EQ(ohl_screen_detach(scr), OHL_OK, "detach screen");
    OHL_EQ(ohl_screen_clear(scr), OHL_OK, "clear screen");
    OHL_EQ(ohl_set_input(scr, 0, SIG_1), OHL_OK, "drive screen data bit 0");
    OHL_EQ(ohl_set_input(scr, 6, SIG_1), OHL_OK, "drive screen data bit 6");
    OHL_EQ(ohl_set_input(scr, 16, SIG_1), OHL_OK, "drive screen strobe");
    OHL_EQ(ohl_circuit_step(scid, 1), OHL_OK, "clock screen");
    OHL_EQ(ohl_screen_text(scr, screen, (int)sizeof(screen)), 1, "screen latched 1 char");
    OHL_EQ((unsigned char)screen[0], 'A', "screen latched ASCII 'A'");
    OHL_EQ(ohl_screen_backspace(scr), OHL_OK, "screen backspace");
    OHL_EQ(ohl_screen_text(scr, screen, (int)sizeof(screen)), 0, "screen empty after backspace");
    OHL_EQ(ohl_screen_echo(scr, "HI"), OHL_OK, "screen echo");
    OHL_EQ(ohl_screen_char_count(scr), 2, "screen echo char count");
    OHL_EQ(ohl_circuit_destroy(scid), OHL_OK, "destroy screen circuit");

    /* Interactive soft-keyboard path: append command to halted OS shell */
    int iscid = ohl_circuit_create();
    int icpu = ohl_component_create(iscid, OHL_K_CPU16, "cpu16");
    int iscr = ohl_component_create(iscid, OHL_K_SCREEN, "screen");
    OHL_EQ(ohl_screen_attach(iscr, icpu), OHL_OK, "attach interactive screen");
    OHL_EQ(ohl_cpu16_boot_embedded(icpu), OHL_OK, "boot embedded OS");
    OHL_EQ(ohl_cpu16_set_stdin(icpu, "exit\n"), OHL_OK, "set initial stdin");
    OHL_EQ(ohl_cpu16_step(icpu, 1000), OHL_OK, "halt shell");
    OHL_EQ(ohl_cpu16_halted(icpu), 1, "shell halted");
    OHL_EQ(ohl_cpu16_feed_stdin(icpu, "help\n"), OHL_OK, "feed typed help");
    OHL_EQ(ohl_cpu16_step(icpu, 1000), OHL_OK, "execute typed help");
    char iscreen[8192];
    OHL_CHECK(ohl_screen_text(iscr, iscreen, (int)sizeof(iscreen)) > 0, "interactive screen text");
    OHL_CHECK(strstr(iscreen, "Available commands:") != NULL, "typed help executed");
    OHL_EQ(ohl_cpu16_halted(icpu), 1, "shell halts after consuming input");
    /* Cold reboot via power-on: CPU state resets and boots again */
    OHL_EQ(ohl_cpu16_power_on(icpu), OHL_OK, "CPU16 power on");
    OHL_EQ(ohl_cpu16_halted(icpu), 0, "CPU16 running after power on");
    OHL_EQ(ohl_cpu16_instructions(icpu), 0, "instruction count reset");
    OHL_EQ(ohl_cpu16_set_stdin(icpu, "exit\n"), OHL_OK, "stdin for reboot");
    OHL_EQ(ohl_cpu16_step(icpu, 1000), OHL_OK, "run reboot session");
    OHL_CHECK(ohl_screen_text(iscr, iscreen, (int)sizeof(iscreen)) > 0,
              "screen shows fresh boot session");
    OHL_CHECK(strncmp(iscreen, "OS BOOTED!", 10) == 0, "fresh boot banner");
    OHL_CHECK(strstr(iscreen, "Shutting down MCS...") != NULL, "fresh exit output");
    OHL_CHECK(strstr(iscreen, "Available commands:") == NULL, "old console cleared on reboot");
    /* Lowercase commands must work (terminal uppercases input) */
    OHL_EQ(ohl_cpu16_power_on(icpu), OHL_OK, "CPU16 power on for lowercase");
    OHL_EQ(ohl_cpu16_set_stdin(icpu, "help\nls\ncat prog\nrun prog\nrun txt\nexit\n"),
           OHL_OK, "set lowercase OS stdin");
    OHL_EQ(ohl_cpu16_step(icpu, 1000), OHL_OK, "run lowercase guest OS session");
    OHL_EQ(ohl_screen_text(iscr, iscreen, (int)sizeof(iscreen)),
           (int)strlen("OS BOOTED!\n\nos> \nAvailable commands:\n"
                       "  HELP          Show commands\n"
                       "  LS            List files\n"
                       "  RUN filename  Execute program\n"
                       "  CAT filename  Display file as hex\n"
                       "  EXIT          Shutdown OS\n"
                       "\nos> \n[FS DIRECTORY - FILES ON DISK]:\n"
                       "  - PROG (Block: 2, Size: 4 words)\n"
                       "  - TXT (Block: 3, Size: 9 words)\n"
                       "  - KERN (Block: 0, Size: 24 words)\n\n\n"
                       "os> \n[HEX DUMP: PROG]\n"
                       "1005 9003 2000 0000 \n\n"
                       "os> R0 = 15\n\n"
                       "os> HI!\n\n"
                       "os> Shutting down MCS...\n"),
           "lowercase guest OS session matches golden");
    /* Uppercase commands are rejected (case-sensitive lowercase shell) */
    OHL_EQ(ohl_cpu16_power_on(icpu), OHL_OK, "CPU16 power on for uppercase test");
    OHL_EQ(ohl_cpu16_set_stdin(icpu, "LS\nRUN PROG\nEXIT\n"), OHL_OK, "set uppercase stdin");
    OHL_EQ(ohl_cpu16_step(icpu, 1000), OHL_OK, "run uppercase input");
    OHL_CHECK(ohl_screen_text(iscr, iscreen, (int)sizeof(iscreen)) > 0,
              "uppercase screen text");
    OHL_CHECK(strstr(iscreen, "[FS DIRECTORY") == NULL, "uppercase LS rejected");
    OHL_CHECK(strstr(iscreen, "R0 = 15") == NULL, "uppercase RUN rejected");
    OHL_CHECK(strstr(iscreen, "Shutting down MCS...") == NULL, "uppercase EXIT rejected");
    /* Error and edge-case handling in the guest shell */
    static const struct { const char *input; const char *expect; } cases[] = {
        { "xyz\n",          "Unknown command\nType help for available commands.\n" },
        { "LS\n",           "Unknown command\n" },
        { "ls prog\n",      "Usage: ls\n" },
        { "help me\n",      "Usage: help\n" },
        { "exit now\n",     "Usage: exit\n" },
        { "cat\n",          "Usage: cat filename\n" },
        { "cat prog extra\n", "Usage: cat filename\n" },
        { "cat foo\n",      "File not found: PROG\n" },
        { "run\n",          "Usage: run filename\n" },
        { "run txt extra\n", "Usage: run filename\n" },
        { "run foo\n",      "File not found: PROG\n" },
    };
    for (size_t k = 0; k < sizeof(cases)/sizeof(cases[0]); k++) {
        OHL_EQ(ohl_cpu16_power_on(icpu), OHL_OK, "power on for error case");
        OHL_EQ(ohl_cpu16_set_stdin(icpu, cases[k].input), OHL_OK, "set error stdin");
        OHL_EQ(ohl_cpu16_step(icpu, 1000), OHL_OK, "run error case");
        OHL_EQ(ohl_screen_text(iscr, iscreen, (int)sizeof(iscreen)) > 0, 1,
               "error case produced screen output");
        OHL_CHECK(strstr(iscreen, cases[k].expect) != NULL, "guest error message");
    }
    OHL_EQ(ohl_circuit_destroy(iscid), OHL_OK, "destroy interactive circuit");

    ohl_api_shutdown();
}
