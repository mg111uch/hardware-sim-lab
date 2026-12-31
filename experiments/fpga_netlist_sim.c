/* OHL netlist simulator CLI: load a .net (FPGASpec -> primitives) and run a
 * tiny script of SET / STEP / SETTLE / GET / CYCLES commands.
 * No external libraries; uses the OHL C core directly. */
#include "circuit.h"
#include "clock.h"
#include "component.h"
#include "compound_logic.h"
#include "fpga_prims.h"
#include "gates.h"
#include "signal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *name;
    Component *comp;
} NamedComp;

static NamedComp *g_comps;
static size_t g_ncomps, g_capcomps;
static Circuit *g_circuit;

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (!p) abort();
    memcpy(p, s, n);
    return p;
}

static NamedComp *find_comp(const char *name)
{
    for (size_t i = 0; i < g_ncomps; i++)
        if (strcmp(g_comps[i].name, name) == 0) return &g_comps[i];
    return NULL;
}

static void add_named(const char *name, Component *comp)
{
    if (g_ncomps == g_capcomps) {
        g_capcomps = g_capcomps ? g_capcomps * 2 : 64;
        g_comps = realloc(g_comps, g_capcomps * sizeof(*g_comps));
        if (!g_comps) abort();
    }
    char *copy = xstrdup(name);
    g_comps[g_ncomps].name = copy;
    g_comps[g_ncomps].comp = comp;
    comp->name = copy; /* component name stays alive until circuit destroy */
    g_ncomps++;
}

static Component *make_comp(const char *name, const char *kind, char **args, int nargs)
{
    if (strcmp(kind, "BUF") == 0) return gate_create(name, G_BUF);
    if (strcmp(kind, "NOT") == 0) return gate_create(name, G_NOT);
    if (strcmp(kind, "AND") == 0) return gate_create(name, G_AND);
    if (strcmp(kind, "OR") == 0) return gate_create(name, G_OR);
    if (strcmp(kind, "XOR") == 0) return gate_create(name, G_XOR);
    if (strcmp(kind, "NAND") == 0) return gate_create(name, G_NAND);
    if (strcmp(kind, "NOR") == 0) return gate_create(name, G_NOR);
    if (strcmp(kind, "FULL_ADDER") == 0) return full_adder_create(name);
    if (strcmp(kind, "FDCE") == 0) return fdce_create(name);
    if (strcmp(kind, "LUT4") == 0 && nargs >= 1)
        return lut4_create(name, (uint16_t)strtoul(args[0], NULL, 0));
    if (strcmp(kind, "BRAM") == 0 && nargs >= 2)
        return bram_create(name, (uint32_t)strtoul(args[0], NULL, 0),
                           (uint32_t)strtoul(args[1], NULL, 0));
    return NULL;
}

static char sig_char(Signal s)
{
    if (s == SIG_0) return '0';
    if (s == SIG_1) return '1';
    if (s == SIG_X) return 'X';
    return 'Z';
}

static Signal parse_sig(const char *s)
{
    if (s[0] == '0') return SIG_0;
    if (s[0] == '1') return SIG_1;
    if (s[0] == 'x' || s[0] == 'X') return SIG_X;
    return SIG_Z;
}

static int load_netlist(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return -1; }
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char *tok[12];
        int nt = 0;
        for (char *p = strtok(line, " \t\r\n"); p && nt < 12;
             p = strtok(NULL, " \t\r\n"))
            tok[nt++] = p;
        if (nt == 0 || tok[0][0] == '#') continue;
        if (strcmp(tok[0], "NETLIST") == 0 || strcmp(tok[0], "MODULE") == 0)
            continue;
        if (strcmp(tok[0], "COMPONENT") == 0 && nt >= 3) {
            Component *c = make_comp(tok[1], tok[2], &tok[3], nt - 3);
            if (!c) { fprintf(stderr, "unknown component kind: %s\n", tok[2]); fclose(f); return -1; }
            if (!circuit_add(g_circuit, c)) { component_destroy(c); fclose(f); return -1; }
            add_named(tok[1], c);
        } else if (strcmp(tok[0], "CONST") == 0 && nt >= 3) {
            NamedComp *nc = find_comp(tok[1]);
            if (!nc) { fprintf(stderr, "CONST unknown component %s\n", tok[1]); fclose(f); return -1; }
            component_set_in(nc->comp, 0, sig_from_bit(atoi(tok[2])));
        } else if (strcmp(tok[0], "WIRE") == 0 && nt >= 5) {
            NamedComp *s = find_comp(tok[1]);
            NamedComp *d = find_comp(tok[3]);
            if (!s || !d) { fprintf(stderr, "WIRE unknown component\n"); fclose(f); return -1; }
            if (circuit_connect(g_circuit, s->comp, (uint32_t)atoi(tok[2]),
                                d->comp, (uint32_t)atoi(tok[4])) != 0) {
                fprintf(stderr, "WIRE failed %s.%s -> %s.%s\n",
                        tok[1], tok[2], tok[3], tok[4]);
                fclose(f); return -1;
            }
        } else {
            fprintf(stderr, "bad netlist line starting: %s\n", tok[0]);
            fclose(f); return -1;
        }
    }
    fclose(f);
    return 0;
}

static int run_script(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return -1; }
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char *tok[12];
        int nt = 0;
        for (char *p = strtok(line, " \t\r\n"); p && nt < 12;
             p = strtok(NULL, " \t\r\n"))
            tok[nt++] = p;
        if (nt == 0 || tok[0][0] == '#') continue;
        if (strcmp(tok[0], "SET") == 0 && nt >= 4) {
            NamedComp *nc = find_comp(tok[1]);
            if (!nc) { fprintf(stderr, "SET unknown %s\n", tok[1]); fclose(f); return -1; }
            component_set_in(nc->comp, (uint32_t)atoi(tok[2]), parse_sig(tok[3]));
        } else if (strcmp(tok[0], "STEP") == 0 && nt >= 2) {
            int n = atoi(tok[1]);
            for (int i = 0; i < n; i++) {
                if (circuit_step(g_circuit) != 0) {
                    fprintf(stderr, "circuit step failed (loop/oscillation)\n");
                    fclose(f); return -1;
                }
                if (circuit_settle(g_circuit) != 0) {
                    fprintf(stderr, "circuit settle after step failed\n");
                    fclose(f); return -1;
                }
            }
        } else if (strcmp(tok[0], "SETTLE") == 0) {
            if (circuit_settle(g_circuit) != 0) {
                fprintf(stderr, "circuit settle failed\n"); fclose(f); return -1;
            }
        } else if (strcmp(tok[0], "GET") == 0 && nt >= 3) {
            NamedComp *nc = find_comp(tok[1]);
            if (!nc) { fprintf(stderr, "GET unknown %s\n", tok[1]); fclose(f); return -1; }
            Signal s = component_out(nc->comp, (uint32_t)atoi(tok[2]));
            printf("RESULT %s %s %c\n", tok[1], tok[2], sig_char(s));
        } else if (strcmp(tok[0], "CYCLES") == 0) {
            printf("CYCLES %llu\n", (unsigned long long)g_circuit->cycles);
        } else {
            fprintf(stderr, "bad script line: %s\n", tok[0]);
            fclose(f); return -1;
        }
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <netlist> <script>\n", argv[0]);
        return 2;
    }
    g_circuit = circuit_create();
    if (load_netlist(argv[1]) != 0) return 1;
    int rc = run_script(argv[2]);
    circuit_destroy(g_circuit);
    for (size_t i = 0; i < g_ncomps; i++) free(g_comps[i].name);
    free(g_comps);
    return rc == 0 ? 0 : 1;
}
