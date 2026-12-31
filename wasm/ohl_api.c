#include "ohl_api.h"

#include "alu.h"
#include "compound.h"
#include "compound_logic.h"
#include "cpu16.h"
#include "demos.h"
#include "gpu4.h"
#include "npu4.h"
#include "reg16.h"
#include "screen.h"
#include "bus.h"
#include "circuit.h"
#include "flipflop.h"
#include "fpga_block.h"
#include "fpga_fabric.h"
#include "fpga_prims.h"
#include "qpu.h"
#include "tsu_pbits.h"
#include "gates.h"
#include "memory.h"
#include "signal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OHL_MAX_HANDLES 4096

enum { H_NONE = 0, H_CIRCUIT = 1, H_COMPONENT = 2, H_VIEW = 3 };

typedef struct {
    int   kind;   /* H_NONE / H_CIRCUIT / H_COMPONENT */
    int   owner;  /* owning circuit id for components; 0 otherwise */
    void *ptr;
} Handle;

static Handle g_handles[OHL_MAX_HANDLES + 1];
static int    g_screen_cpu[OHL_MAX_HANDLES + 1];     /* screen handle -> CPU handle */
static size_t g_screen_cursor[OHL_MAX_HANDLES + 1];  /* bytes already pulled */
static int    g_high = 0;
static int    g_initialized = 0;

static int handle_alloc(int kind, int owner, void *ptr)
{
    for (int id = 1; id <= OHL_MAX_HANDLES; id++) {
        if (g_handles[id].kind == H_NONE) {
            g_handles[id].kind  = kind;
            g_handles[id].owner = owner;
            g_handles[id].ptr   = ptr;
            if (id > g_high) g_high = id;
            return id;
        }
    }
    return OHL_ERR_NOMEM;
}

static void handle_free(int id)
{
    if (id < 1 || id > OHL_MAX_HANDLES) return;
    g_screen_cpu[id] = 0;
    g_screen_cursor[id] = 0;
    g_handles[id].kind  = H_NONE;
    g_handles[id].owner = 0;
    g_handles[id].ptr   = NULL;
    while (g_high > 0 && g_handles[g_high].kind == H_NONE) g_high--;
}

static Handle *handle_get(int id, int kind)
{
    if (!g_initialized || id < 1 || id > g_high) return NULL;
    if (g_handles[id].kind != kind) return NULL;
    return &g_handles[id];
}

static int find_handle(void *ptr)
{
    for (int id = 1; id <= g_high; id++) {
        if (g_handles[id].kind == H_COMPONENT && g_handles[id].ptr == ptr)
            return id;
    }
    return -1;
}

static Circuit *circuit_get(int cid)
{
    Handle *h = handle_get(cid, H_CIRCUIT);
    if (!h) h = handle_get(cid, H_VIEW); /* read-only hierarchy view */
    return h ? (Circuit *)h->ptr : NULL;
}

static Circuit *mutable_circuit(int cid)
{
    Handle *h = handle_get(cid, H_CIRCUIT);
    return h ? (Circuit *)h->ptr : NULL;
}

static Circuit *owner_circuit(int id)
{
    Handle *h = handle_get(id, H_COMPONENT);
    if (!h) return NULL;
    Handle *o = handle_get(h->owner, H_CIRCUIT);
    return o ? (Circuit *)o->ptr : NULL;
}

static Component *component_get(int id, int cid)
{
    Handle *h = handle_get(id, H_COMPONENT);
    if (!h) return NULL;
    if (cid > 0 && h->owner != cid) return NULL;
    return (Component *)h->ptr;
}

static int kind_from_component(const Component *c)
{
    const char *k = c->kind;
    if (strcmp(k, "RAM16") == 0)  return OHL_K_RAM16;
    if (strcmp(k, "DISK16") == 0) return OHL_K_DISK16;
    if (strcmp(k, "BUS16") == 0)  return OHL_K_BUS16;
    if (strcmp(k, "DEC16") == 0)  return OHL_K_DEC16;
    if (strcmp(k, "SCREEN16") == 0) return OHL_K_SCREEN;
    if (strcmp(k, "NPU4") == 0) return OHL_K_NPU4;
    if (strcmp(k, "GPU4") == 0) return OHL_K_GPU4;
    if (strcmp(k, "LUT4") == 0) return OHL_K_LUT4;
    if (strcmp(k, "FDCE") == 0) return OHL_K_FDCE;
    if (strcmp(k, "BRAM") == 0) return OHL_K_BRAM;
    if (strcmp(k, "HALF_ADDER") == 0)  return OHL_K_HALF_ADDER;
    if (strcmp(k, "FULL_ADDER") == 0)  return OHL_K_FULL_ADDER;
    if (strcmp(k, "ADDER8") == 0)      return OHL_K_ADDER8_C;
    if (strcmp(k, "ADDER16") == 0)     return OHL_K_ADDER16;
    if (strcmp(k, "ALU16") == 0)       return OHL_K_ALU16;
    if (strcmp(k, "REG16") == 0)       return OHL_K_REG16;
    if (strcmp(k, "PC16") == 0)        return OHL_K_PC16;
    if (strcmp(k, "IR16") == 0)        return OHL_K_IR16;
    if (strcmp(k, "REGFILE4X16") == 0) return OHL_K_REGFILE4X16;
    if (strcmp(k, "CPU16") == 0)       return OHL_K_CPU16;
    if (strcmp(k, "FPGA") == 0)        return OHL_K_FPGA;
    if (strcmp(k, "TSU") == 0)         return OHL_K_TSU;
    if (strcmp(k, "FABRIC") == 0)      return OHL_K_FABRIC;
    if (strcmp(k, "QPU") == 0)         return OHL_K_QPU;
    if (c->clock) {
        return c->n_in == 8 ? OHL_K_REG8 : OHL_K_DFF;
    }
    if (strcmp(k, "NAND") == 0) return OHL_K_NAND;
    if (strcmp(k, "NOT")  == 0) return OHL_K_NOT;
    if (strcmp(k, "AND")  == 0) return OHL_K_AND;
    if (strcmp(k, "OR")   == 0) return OHL_K_OR;
    if (strcmp(k, "XOR")  == 0) return OHL_K_XOR;
    if (strcmp(k, "NOR")  == 0) return OHL_K_NOR;
    if (strcmp(k, "BUF")  == 0) return OHL_K_BUF;
    return -1;
}

int ohl_api_init(void)
{
    if (!g_initialized) {
        memset(g_handles, 0, sizeof(g_handles));
        g_high = 0;
        g_initialized = 1;
    }
    return OHL_OK;
}

void ohl_api_shutdown(void)
{
    if (!g_initialized) return;
    for (int id = 1; id <= g_high; id++) {
        if (g_handles[id].kind == H_CIRCUIT) circuit_destroy((Circuit *)g_handles[id].ptr);
    }
    memset(g_handles, 0, sizeof(g_handles));
    memset(g_screen_cpu, 0, sizeof(g_screen_cpu));
    memset(g_screen_cursor, 0, sizeof(g_screen_cursor));
    g_high = 0;
    g_initialized = 0;
}

int ohl_circuit_create(void)
{
    if (!g_initialized && ohl_api_init() != OHL_OK) return OHL_ERR_STATE;
    Circuit *c = circuit_create();
    int cid = handle_alloc(H_CIRCUIT, 0, c);
    if (cid < 0) { circuit_destroy(c); return cid; }
    return cid;
}

int ohl_close_views(void)
{
    for (int id = 1; id <= g_high; id++) {
        if (g_handles[id].kind != H_VIEW) continue;
        for (int j = 1; j <= g_high; j++)
            if (g_handles[j].kind == H_COMPONENT && g_handles[j].owner == id)
                handle_free(j);
        handle_free(id);
    }
    return OHL_OK;
}

int ohl_circuit_destroy(int cid)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return OHL_ERR_HANDLE;
    ohl_close_views();
    for (int id = 1; id <= g_high; id++)
        if (g_handles[id].kind == H_COMPONENT && g_handles[id].owner == cid)
            handle_free(id);
    handle_free(cid);
    circuit_destroy(c);
    return OHL_OK;
}

int ohl_circuit_schedule(int cid)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;
    return circuit_schedule(c) == 0 ? OHL_OK : OHL_ERR_LOOP;
}

int ohl_circuit_step(int cid, int cycles)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;
    if (cycles < 0) return OHL_ERR_ARG;
    for (int i = 0; i < cycles; i++)
        if (circuit_step(c) != 0) return OHL_ERR_LOOP;
    return OHL_OK;
}

int ohl_circuit_settle(int cid)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;
    return circuit_settle(c) == 0 ? OHL_OK : OHL_ERR_LOOP;
}

int ohl_circuit_reset(int cid)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;
    circuit_reset(c);
    return OHL_OK;
}

int ohl_circuit_cycles(int cid)
{
    Circuit *c = circuit_get(cid);
    if (!c) return OHL_ERR_HANDLE;
    return (int)c->cycles;
}

int ohl_circuit_count(int cid)
{
    Circuit *c = circuit_get(cid);
    if (!c) return OHL_ERR_HANDLE;
    return (int)c->n_comps;
}

int ohl_circuit_wire_count(int cid)
{
    Circuit *c = circuit_get(cid);
    if (!c) return OHL_ERR_HANDLE;
    return (int)c->n_wires;
}

int ohl_circuit_component_id(int cid, int index)
{
    Circuit *c = circuit_get(cid);
    if (!c) return OHL_ERR_HANDLE;
    if (index < 0 || (size_t)index >= c->n_comps) return OHL_ERR_ARG;
    return find_handle(c->comps[index]);
}

int ohl_circuit_wire(int cid, int index, int *src_id, int *sp,
                     int *dst_id, int *dp)
{
    Circuit *c = circuit_get(cid);
    if (!c) return OHL_ERR_HANDLE;
    if (index < 0 || (size_t)index >= c->n_wires || !src_id || !sp || !dst_id || !dp)
        return OHL_ERR_ARG;
    const Wire *w = &c->wires[index];
    int s = find_handle(w->src);
    int d = find_handle(w->dst);
    if (s < 0 || d < 0) return OHL_ERR_STATE;
    *src_id = s; *sp = (int)w->src_port;
    *dst_id = d; *dp = (int)w->dst_port;
    return OHL_OK;
}

static const char *kind_label(int kind)
{
    switch (kind) {
    case OHL_K_NAND: return "nand";
    case OHL_K_NOT:  return "not";
    case OHL_K_AND:  return "and";
    case OHL_K_OR:   return "or";
    case OHL_K_XOR:  return "xor";
    case OHL_K_NOR:  return "nor";
    case OHL_K_BUF:  return "buf";
    case OHL_K_DFF:  return "dff";
    case OHL_K_REG8:  return "reg8";
    case OHL_K_RAM16: return "ram16";
    case OHL_K_DISK16: return "disk16";
    case OHL_K_BUS16: return "bus16";
    case OHL_K_DEC16: return "dec16";
    case OHL_K_SCREEN: return "screen16";
    case OHL_K_NPU4:   return "npu4";
    case OHL_K_GPU4:   return "gpu4";
    case OHL_K_LUT4:   return "lut4";
    case OHL_K_FDCE:   return "fdce";
    case OHL_K_BRAM:   return "bram";
    case OHL_K_HALF_ADDER:  return "half_adder";
    case OHL_K_FULL_ADDER:  return "full_adder";
    case OHL_K_ADDER8_C:    return "adder8";
    case OHL_K_ADDER16:     return "adder16";
    case OHL_K_ALU16:       return "alu16";
    case OHL_K_REG16:       return "reg16";
    case OHL_K_PC16:        return "pc16";
    case OHL_K_IR16:        return "ir16";
    case OHL_K_REGFILE4X16: return "regfile4x16";
    case OHL_K_CPU16:       return "cpu16";
    case OHL_K_FPGA:        return "fpga";
    case OHL_K_TSU:         return "tsu";
    case OHL_K_FABRIC:      return "fabric";
    case OHL_K_QPU:         return "qpu";
    default:          return "comp";
    }
}

int ohl_component_create(int cid, int kind, const char *name)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;

    char generated[40];
    if (!name || !*name)
        snprintf(generated, sizeof(generated), "%s_%d", kind_label(kind), (int)c->n_comps + 1);
    const char *owned = circuit_strdup(c, (name && *name) ? name : generated);
    if (!owned) return OHL_ERR_NOMEM;

    Component *comp = NULL;
    if (kind >= OHL_K_NAND && kind <= OHL_K_BUF)
        comp = gate_create(owned, (GateKind)kind);
    else if (kind == OHL_K_DFF)
        comp = dff_create(owned);
    else if (kind == OHL_K_REG8)
        comp = reg8_create(owned);
    else if (kind == OHL_K_RAM16)
        comp = ram16_create(owned);
    else if (kind == OHL_K_DISK16)
        comp = disk16_create(owned);
    else if (kind == OHL_K_BUS16)
        comp = bus16_create(owned, 2);
    else if (kind == OHL_K_DEC16)
        comp = addr_decoder16_create(owned);
    else if (kind == OHL_K_SCREEN)
        comp = screen16_create(owned);
    else if (kind == OHL_K_NPU4)
        comp = npu4_create(owned);
    else if (kind == OHL_K_GPU4)
        comp = gpu4_create(owned);
    else if (kind == OHL_K_LUT4)
        comp = lut4_create(owned, 0x6996u); /* default: 4-input XOR parity */
    else if (kind == OHL_K_FDCE)
        comp = fdce_create(owned);
    else if (kind == OHL_K_BRAM)
        comp = bram16_create(owned);
    else if (kind == OHL_K_HALF_ADDER)
        comp = half_adder_create(owned);
    else if (kind == OHL_K_FULL_ADDER)
        comp = full_adder_create(owned);
    else if (kind == OHL_K_ADDER8_C)
        comp = adder8_compound_create(owned);
    else if (kind == OHL_K_ADDER16)
        comp = adder16_create(owned);
    else if (kind == OHL_K_ALU16)
        comp = alu16_create(owned);
    else if (kind == OHL_K_REG16 || kind == OHL_K_IR16)
        comp = (kind == OHL_K_IR16) ? ir16_create(owned) : reg16_create(owned);
    else if (kind == OHL_K_PC16)
        comp = pc16_create(owned);
    else if (kind == OHL_K_REGFILE4X16)
        comp = regfile4x16_create(owned);
    else if (kind == OHL_K_CPU16)
        comp = cpu16_create(owned);
    else if (kind == OHL_K_FPGA)
        comp = fpga_block_create(owned);
    else if (kind == OHL_K_TSU)
        comp = tsu_create(owned);
    else if (kind == OHL_K_FABRIC)
        comp = fabric_create(owned);
    else if (kind == OHL_K_QPU)
        comp = qpu_create(owned);
    else
        return OHL_ERR_ARG;

    if (!circuit_add(c, comp)) { component_destroy(comp); return OHL_ERR_STATE; }
    int id = handle_alloc(H_COMPONENT, cid, comp);
    if (id < 0) return id; /* circuit owns comp and frees it on destroy */
    return id;
}

int ohl_component_kind(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp) return OHL_ERR_HANDLE;
    return kind_from_component(comp);
}

int ohl_component_owner(int id)
{
    Handle *h = handle_get(id, H_COMPONENT);
    if (h) return h->owner;
    if (handle_get(id, H_CIRCUIT)) return id;
    return OHL_ERR_HANDLE;
}

int ohl_find_component(int cid, const char *name)
{
    Circuit *c = circuit_get(cid);
    if (!c || !name) return OHL_ERR_ARG;
    for (size_t i = 0; i < c->n_comps; i++) {
        int id = find_handle(c->comps[i]);
        if (id > 0 && c->comps[i]->name && strcmp(c->comps[i]->name, name) == 0)
            return id;
    }
    return OHL_ERR_HANDLE;
}

int ohl_component_name(int id, char *buf, int cap)
{
    Component *comp = component_get(id, 0);
    if (!comp || !buf || cap <= 0) return OHL_ERR_ARG;
    int n = snprintf(buf, (size_t)cap, "%s", comp->name ? comp->name : "");
    return n;
}

int ohl_component_n_in(int id)
{
    Component *comp = component_get(id, 0);
    return comp ? (int)comp->n_in : OHL_ERR_HANDLE;
}

int ohl_component_n_out(int id)
{
    Component *comp = component_get(id, 0);
    return comp ? (int)comp->n_out : OHL_ERR_HANDLE;
}

int ohl_component_input(int id, int port)
{
    Component *comp = component_get(id, 0);
    if (!comp || port < 0 || (uint32_t)port >= comp->n_in) return OHL_ERR_ARG;
    return (int)comp->in[port];
}

int ohl_component_output(int id, int port)
{
    Component *comp = component_get(id, 0);
    if (!comp || port < 0 || (uint32_t)port >= comp->n_out) return OHL_ERR_ARG;
    return (int)comp->out[port];
}

int ohl_set_input(int id, int port, int sig)
{
    Component *comp = component_get(id, 0);
    if (!comp) return OHL_ERR_HANDLE;
    if (port < 0 || (uint32_t)port >= comp->n_in || (unsigned)sig > SIG_X)
        return OHL_ERR_ARG;
    Circuit *c = owner_circuit(id);
    if (!c) return OHL_ERR_STATE;
    for (size_t i = 0; i < c->n_wires; i++)
        if (c->wires[i].dst == comp && c->wires[i].dst_port == (uint32_t)port)
            return OHL_ERR_ARG; /* input is driven by a wire */
    component_set_in(comp, (uint32_t)port, (Signal)sig);
    return OHL_OK;
}

int ohl_force_dff(int id, int sig)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_DFF) return OHL_ERR_ARG;
    if ((unsigned)sig > SIG_X) return OHL_ERR_ARG;
    dff_force(comp, (Signal)sig);
    return OHL_OK;
}

int ohl_force_reg8(int id, uint8_t value)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_REG8) return OHL_ERR_ARG;
    reg8_force(comp, value);
    return OHL_OK;
}

int ohl_connect(int cid, int src_id, int sp, int dst_id, int dp)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;
    Component *src = component_get(src_id, cid);
    Component *dst = component_get(dst_id, cid);
    if (!src || !dst) return OHL_ERR_HANDLE;
    if (sp < 0 || dp < 0) return OHL_ERR_ARG;
    return circuit_connect(c, src, (uint32_t)sp, dst, (uint32_t)dp) == 0
           ? OHL_OK : OHL_ERR_WIRE;
}

int ohl_wire_remove(int cid, int index)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;
    return circuit_remove_wire(c, (size_t)index) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_component_destroy(int id)
{
    Handle *h = handle_get(id, H_COMPONENT);
    if (!h) return OHL_ERR_HANDLE;
    Circuit *c = owner_circuit(id);
    if (!c) return OHL_ERR_STATE;
    Component *comp = (Component *)h->ptr;
    if (circuit_remove_component(c, comp) != 0) return OHL_ERR_STATE;
    handle_free(id);
    return OHL_OK;
}

int ohl_signal_buffer(int cid, uint8_t *buf, int cap)
{
    Circuit *c = circuit_get(cid);
    if (!c) return OHL_ERR_HANDLE;
    if (!buf || cap < 0) return OHL_ERR_ARG;

    int total = 0;
    for (size_t i = 0; i < c->n_comps; i++)
        total += 2 + (int)c->comps[i]->n_in + (int)c->comps[i]->n_out;
    if (cap < total) return OHL_ERR_NOMEM;

    int p = 0;
    for (size_t i = 0; i < c->n_comps; i++) {
        const Component *comp = c->comps[i];
        buf[p++] = (uint8_t)comp->n_in;
        buf[p++] = (uint8_t)comp->n_out;
        for (uint32_t j = 0; j < comp->n_in;  j++) buf[p++] = comp->in[j];
        for (uint32_t j = 0; j < comp->n_out; j++) buf[p++] = comp->out[j];
    }
    return total;
}

static int append(char *buf, int cap, int *pos, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + *pos, (size_t)(cap - *pos), fmt, ap);
    va_end(ap);
    if (n < 0 || *pos + n >= cap) return -1;
    *pos += n;
    return 0;
}

static int append_name(char *buf, int cap, int *pos, const char *s)
{
    if (!s) return 0;
    for (const char *p = s; *p; p++) {
        char esc[3] = { '\\', *p, '\0' };
        const char *piece = (*p == '"' || *p == '\\') ? esc : (char[]){ *p, '\0' };
        if (append(buf, cap, pos, "%s", piece) != 0) return -1;
    }
    return 0;
}

int ohl_circuit_to_json(int cid, char *buf, int cap)
{
    Circuit *c = mutable_circuit(cid);
    if (!c || !buf || cap <= 0) return OHL_ERR_ARG;
    int pos = 0;
    if (append(buf, cap, &pos,
               "{\"version\":1,\"cycles\":%llu,\"components\":[",
               (unsigned long long)c->cycles) != 0) return OHL_ERR_NOMEM;

    for (size_t i = 0; i < c->n_comps; i++) {
        Component *comp = c->comps[i];
        int id = find_handle(comp);
        int kind = kind_from_component(comp);
        if (append(buf, cap, &pos, "%s{\"id\":%d,\"kind\":%d,\"name\":\"",
                   i ? "," : "", id, kind) != 0) return OHL_ERR_NOMEM;
        if (append_name(buf, cap, &pos, comp->name) != 0) return OHL_ERR_NOMEM;
        if (append(buf, cap, &pos, "\"}") != 0) return OHL_ERR_NOMEM;
    }
    if (append(buf, cap, &pos, "],\"wires\":[") != 0) return OHL_ERR_NOMEM;

    for (size_t i = 0; i < c->n_wires; i++) {
        int s = find_handle(c->wires[i].src);
        int d = find_handle(c->wires[i].dst);
        if (append(buf, cap, &pos, "%s{\"src\":%d,\"sp\":%u,\"dst\":%d,\"dp\":%u}",
                   i ? "," : "", s, c->wires[i].src_port, d, c->wires[i].dst_port) != 0)
            return OHL_ERR_NOMEM;
    }
    if (append(buf, cap, &pos, "]}") != 0) return OHL_ERR_NOMEM;
    return pos;
}

int ohl_api_sync_handles(int cid)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return OHL_ERR_HANDLE;
    for (size_t i = 0; i < c->n_comps; i++) {
        if (find_handle(c->comps[i]) >= 0) continue;
        int id = handle_alloc(H_COMPONENT, cid, c->comps[i]);
        if (id < 0) return id;
    }
    return (int)c->n_comps;
}

int ohl_bus16_create(int cid, const char *name, int drivers)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return OHL_ERR_HANDLE;
    if (drivers < 1 || drivers > 8) return OHL_ERR_ARG;
    char generated[40];
    if (!name || !*name)
        snprintf(generated, sizeof(generated), "bus16_%d", (int)c->n_comps + 1);
    const char *owned = circuit_strdup(c, (name && *name) ? name : generated);
    if (!owned) return OHL_ERR_NOMEM;
    Component *comp = bus16_create(owned, (uint32_t)drivers);
    if (!circuit_add(c, comp)) { component_destroy(comp); return OHL_ERR_STATE; }
    return handle_alloc(H_COMPONENT, cid, comp);
}

int ohl_ram16_write(int id, uint16_t addr, uint16_t value)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_RAM16) return OHL_ERR_ARG;
    return ram16_write_word(comp, addr, value) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_ram16_read(int id, uint16_t addr)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_RAM16) return OHL_ERR_ARG;
    uint16_t value = 0;
    return ram16_read_word(comp, addr, &value) == 0 ? (int)value : OHL_ERR_ARG;
}

int ohl_ram16_load_block(int id, const char *disk_filename,
                         uint16_t block, uint16_t dst_addr, uint16_t count)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_RAM16 || !disk_filename)
        return OHL_ERR_ARG;
    /* Reads the file immediately; the path string is not retained. */
    return ram16_load_block(comp, disk_filename, block, dst_addr, count) == 0
           ? OHL_OK : OHL_ERR_ARG;
}

int ohl_disk16_load(int id, const char *disk_filename)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_DISK16 || !disk_filename)
        return OHL_ERR_ARG;
    return disk16_load_file(comp, disk_filename) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_disk16_word(int id, uint16_t block, uint16_t offset)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_DISK16) return OHL_ERR_ARG;
    uint16_t value = 0;
    return disk16_read_word(comp, block, offset, &value) == 0
           ? (int)value : OHL_ERR_ARG;
}

int ohl_system_load_disk(int ram_id, int disk_id, const char *disk_filename)
{
    Component *ram = component_get(ram_id, 0);
    Component *disk = component_get(disk_id, 0);
    if (!ram || !disk || kind_from_component(ram) != OHL_K_RAM16 ||
        kind_from_component(disk) != OHL_K_DISK16 || !disk_filename)
        return OHL_ERR_ARG;
    return system_load_disk_image(ram, disk, disk_filename) == 0
           ? OHL_OK : OHL_ERR_ARG;
}

static Circuit *subcircuit_of(const Component *c)
{
    CompoundData *cd = compound_data(c);
    if (cd) return cd->sub;
    if (c && strcmp(c->kind, "CPU16") == 0) return cpu16_subcircuit(c);
    return NULL;
}

static int count_tree(const Component *c)
{
    Circuit *sub = subcircuit_of(c);
    if (!sub) return 1;
    int total = 1;
    for (size_t i = 0; i < sub->n_comps; i++)
        total += count_tree(sub->comps[i]);
    return total;
}

int ohl_compound_count(int id)
{
    Component *comp = component_get(id, 0);
    return comp ? count_tree(comp) : OHL_ERR_HANDLE;
}

int ohl_compound_has_sub(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp) return OHL_ERR_HANDLE;
    return subcircuit_of(comp) ? 1 : 0;
}

int ohl_compound_view(int id)
{
    Handle *h = handle_get(id, H_COMPONENT);
    if (!h) return OHL_ERR_HANDLE;
    Circuit *sub = subcircuit_of((Component *)h->ptr);
    if (!sub) return OHL_ERR_ARG;
    int parent = h->owner;
    ohl_close_views(); /* one active hierarchy path at a time */
    int vid = handle_alloc(H_VIEW, parent, sub);
    if (vid < 0) return vid;
    for (size_t i = 0; i < sub->n_comps; i++) {
        if (find_handle(sub->comps[i]) >= 0) continue;
        int cid = handle_alloc(H_COMPONENT, vid, sub->comps[i]);
        if (cid < 0) { ohl_close_views(); return cid; }
    }
    return vid;
}

int ohl_screen_attach(int screen_id, int cpu_id)
{
    Component *s = component_get(screen_id, 0);
    Component *c = component_get(cpu_id, 0);
    if (!s || kind_from_component(s) != OHL_K_SCREEN ||
        !c || kind_from_component(c) != OHL_K_CPU16) return OHL_ERR_ARG;
    g_screen_cpu[screen_id] = cpu_id;
    g_screen_cursor[screen_id] = 0;
    return OHL_OK;
}

int ohl_screen_detach(int screen_id)
{
    Component *s = component_get(screen_id, 0);
    if (!s || kind_from_component(s) != OHL_K_SCREEN) return OHL_ERR_ARG;
    g_screen_cpu[screen_id] = 0;
    g_screen_cursor[screen_id] = 0;
    return OHL_OK;
}

static char g_screen_pull[131072];

static void screen_pull_console(int screen_id)
{
    int cpu_id = g_screen_cpu[screen_id];
    if (cpu_id <= 0) return;
    Component *cpu = component_get(cpu_id, 0);
    if (!cpu || kind_from_component(cpu) != OHL_K_CPU16) return;
    Component *scr = component_get(screen_id, 0);
    if (!scr || kind_from_component(scr) != OHL_K_SCREEN) return;
    int n = cpu16_console(cpu, g_screen_pull, (int)sizeof(g_screen_pull));
    if (n < 0) return;
    size_t cur = g_screen_cursor[screen_id];
    if ((size_t)n > cur) {
        screen16_feed(scr, g_screen_pull + cur, (size_t)n - cur);
        cur = (size_t)n;
    }
    g_screen_cursor[screen_id] = cur;
}

int ohl_screen_text(int screen_id, char *buf, int cap)
{
    Component *s = component_get(screen_id, 0);
    if (!s || kind_from_component(s) != OHL_K_SCREEN) return OHL_ERR_ARG;
    screen_pull_console(screen_id);
    if (!buf || cap <= 0) return OHL_ERR_ARG;
    return screen16_text(s, buf, cap);
}

int ohl_screen_clear(int screen_id)
{
    Component *s = component_get(screen_id, 0);
    if (!s || kind_from_component(s) != OHL_K_SCREEN) return OHL_ERR_ARG;
    screen_pull_console(screen_id);
    screen16_clear(s);
    int cpu_id = g_screen_cpu[screen_id];
    if (cpu_id > 0) {
        Component *cpu = component_get(cpu_id, 0);
        if (cpu && kind_from_component(cpu) == OHL_K_CPU16) {
            int n = cpu16_console(cpu, g_screen_pull, (int)sizeof(g_screen_pull));
            if (n >= 0) g_screen_cursor[screen_id] = (size_t)n;
        }
    }
    return OHL_OK;
}

int ohl_npu4_result(int id, int row)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_NPU4 || row < 0 || row > 3)
        return OHL_ERR_ARG;
    return (int)npu4_read_row(comp, row);
}

int ohl_gpu4_result(int id, int row)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_GPU4 || row < 0 || row > 3)
        return OHL_ERR_ARG;
    return (int)gpu4_read_row(comp, row);
}

static Component *gpu_get(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_GPU4 ? comp : NULL;
}

int ohl_gpu4_set_lanes(int id, int lanes)
{
    Component *comp = gpu_get(id);
    if (!comp) return OHL_ERR_ARG;
    return gpu4_set_lanes(comp, lanes) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_gpu4_lanes(int id)
{
    Component *comp = gpu_get(id);
    return comp ? gpu4_lanes(comp) : OHL_ERR_ARG;
}

int ohl_gpu4_set_thread_blocks(int id, int blocks)
{
    Component *comp = gpu_get(id);
    if (!comp) return OHL_ERR_ARG;
    return gpu4_set_thread_blocks(comp, blocks) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_gpu4_thread_blocks(int id)
{
    Component *comp = gpu_get(id);
    return comp ? gpu4_thread_blocks(comp) : OHL_ERR_ARG;
}

int ohl_gpu4_lane_peek(int id, int lane)
{
    Component *comp = gpu_get(id);
    return comp ? gpu4_lane_peek(comp, lane) : OHL_ERR_ARG;
}

int ohl_gpu4_shared_peek(int id, int which, int r, int c)
{
    Component *comp = gpu_get(id);
    return comp ? gpu4_shared_peek(comp, which, r, c) : OHL_ERR_ARG;
}

int ohl_lut4_set_table(int id, int table)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_LUT4) return OHL_ERR_ARG;
    return lut4_set_table(comp, (uint16_t)table) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_lut4_get_table(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_LUT4) return OHL_ERR_ARG;
    return (int)lut4_get_table(comp);
}

int ohl_fpga_ff_force(int id, int sig)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_FDCE || (unsigned)sig > SIG_X)
        return OHL_ERR_ARG;
    fdce_force(comp, (Signal)sig);
    return OHL_OK;
}

int ohl_bram_create(int cid, const char *name, int addr_bits, int width)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return OHL_ERR_HANDLE;
    if (addr_bits < 1 || addr_bits > 16 || width < 1 || width > 32)
        return OHL_ERR_ARG;
    char generated[40];
    if (!name || !*name)
        snprintf(generated, sizeof(generated), "bram_%d", (int)c->n_comps + 1);
    const char *owned = circuit_strdup(c, (name && *name) ? name : generated);
    if (!owned) return OHL_ERR_NOMEM;
    Component *comp = bram_create(owned, (uint32_t)addr_bits, (uint32_t)width);
    if (!comp) return OHL_ERR_ARG;
    if (!circuit_add(c, comp)) { component_destroy(comp); return OHL_ERR_STATE; }
    return handle_alloc(H_COMPONENT, cid, comp);
}

int ohl_bram_write(int id, int addr, int value)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_BRAM || addr < 0)
        return OHL_ERR_ARG;
    return bram_write_word(comp, (uint32_t)addr, (uint32_t)value) == 0
           ? OHL_OK : OHL_ERR_ARG;
}

int ohl_bram_read(int id, int addr)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_BRAM || addr < 0)
        return OHL_ERR_ARG;
    uint32_t value = 0;
    if (bram_read_word(comp, (uint32_t)addr, &value) != 0) return OHL_ERR_ARG;
    return (int)value;
}

static Component *fpga_get(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_FPGA ? comp : NULL;
}

int ohl_fpga_load_w(int id, int table)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_load_w(comp, (uint16_t)table);
    return OHL_OK;
}

int ohl_fpga_load_a(int id, int word)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_load_a(comp, (uint16_t)word);
    return OHL_OK;
}

int ohl_fpga_exec(int id, int addr)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_exec(comp, (uint16_t)addr);
    return (int)fpga_block_result(comp);
}

int ohl_fpga_read(int id, int addr)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    uint16_t word = 0;
    if (fpga_block_read_word(comp, (uint16_t)addr, &word) != 0) return OHL_ERR_ARG;
    fpga_block_read(comp, (uint16_t)addr);
    return (int)word;
}

int ohl_fpga_write(int id, int addr, int word)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_write_word(comp, (uint16_t)addr, (uint16_t)word);
    return OHL_OK;
}

int ohl_fpga_clear(int id)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_clear(comp);
    return OHL_OK;
}

int ohl_fpga_result(int id)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_result(comp) : OHL_ERR_ARG;
}

int ohl_fpga_done(int id)
{
    Component *comp = fpga_get(id);
    return comp ? fpga_block_done(comp) : OHL_ERR_ARG;
}

int ohl_fpga_table(int id)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_table(comp) : OHL_ERR_ARG;
}

int ohl_fpga_wr_ptr(int id)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_wr_ptr(comp) : OHL_ERR_ARG;
}

int ohl_fpga_reset_config(int id)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    FpgaBlockConfig cfg;
    fpga_block_config_default(&cfg);
    return fpga_block_configure(comp, &cfg) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fpga_set_lut_table(int id, int tile, int table)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fpga_block_set_lut(comp, tile, (uint16_t)table) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fpga_get_lut_table(int id, int tile)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_get_lut(comp, tile) : OHL_ERR_ARG;
}

int ohl_fpga_set_lut_in(int id, int tile, int pin, int node)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fpga_block_set_lut_in(comp, tile, pin, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fpga_set_ff_d(int id, int tile, int node)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fpga_block_set_ff_d(comp, tile, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fpga_set_ff_ce(int id, int tile, int node)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fpga_block_set_ff_ce(comp, tile, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fpga_set_ff_clr(int id, int tile, int node)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fpga_block_set_ff_clr(comp, tile, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fpga_set_out_bit(int id, int bit, int node)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fpga_block_set_out(comp, bit, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fpga_tick(int id)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_tick(comp);
    return OHL_OK;
}

int ohl_fpga_eval_result(int id)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_eval_result(comp) : OHL_ERR_ARG;
}

int ohl_fpga_force_ff(int id, int tile, int sig)
{
    Component *comp = fpga_get(id);
    if (!comp || (unsigned)sig > SIG_X) return OHL_ERR_ARG;
    fpga_block_force_ff(comp, tile, (Signal)sig);
    return OHL_OK;
}

int ohl_fpga_ff_value(int id, int tile)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_ff_value(comp, tile) : OHL_ERR_ARG;
}

int ohl_fpga_node_value(int id, int node)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_node_value(comp, node) : OHL_ERR_ARG;
}

int ohl_fpga_set_reg(int id, int value)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_set_reg(comp, (uint16_t)value);
    return OHL_OK;
}

int ohl_fpga_get_reg(int id)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_get_reg(comp) : OHL_ERR_ARG;
}

int ohl_fpga_set_wr_ptr(int id, int value)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_set_wr_ptr(comp, (uint16_t)value);
    return OHL_OK;
}

int ohl_fpga_set_rd_ptr(int id, int value)
{
    Component *comp = fpga_get(id);
    if (!comp) return OHL_ERR_ARG;
    fpga_block_set_rd_ptr(comp, (uint16_t)value);
    return OHL_OK;
}

int ohl_fpga_rd_ptr(int id)
{
    Component *comp = fpga_get(id);
    return comp ? (int)fpga_block_rd_ptr(comp) : OHL_ERR_ARG;
}

static Component *tsu_get(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_TSU ? comp : NULL;
}

int ohl_tsu_load_w(int id, int word)
{
    Component *comp = tsu_get(id);
    if (!comp) return OHL_ERR_ARG;
    tsu_load_w(comp, (uint16_t)word);
    return OHL_OK;
}

int ohl_tsu_load_a(int id, int word)
{
    Component *comp = tsu_get(id);
    if (!comp) return OHL_ERR_ARG;
    tsu_load_a(comp, (uint16_t)word);
    return OHL_OK;
}

int ohl_tsu_set_seed(int id, int seed)
{
    Component *comp = tsu_get(id);
    if (!comp) return OHL_ERR_ARG;
    tsu_set_seed(comp, (uint32_t)seed);
    return OHL_OK;
}

int ohl_tsu_seed(int id)
{
    Component *comp = tsu_get(id);
    if (!comp) return OHL_ERR_ARG;
    return (int)(tsu_seed(comp) & 0x7FFFFFFFu);
}

int ohl_tsu_clear(int id)
{
    Component *comp = tsu_get(id);
    if (!comp) return OHL_ERR_ARG;
    tsu_clear(comp);
    return OHL_OK;
}

int ohl_tsu_run(int id, int sweeps, int beta_start_q4, int beta_end_q4)
{
    Component *comp = tsu_get(id);
    if (!comp) return OHL_ERR_ARG;
    if (tsu_run(comp, sweeps, beta_start_q4, beta_end_q4, NULL) != 0)
        return OHL_ERR_ARG;
    return tsu_state(comp);
}

int ohl_tsu_read(int id, int addr)
{
    Component *comp = tsu_get(id);
    if (!comp) return OHL_ERR_ARG;
    tsu_read(comp, addr);
    return tsu_state(comp);
}

int ohl_tsu_state(int id)
{
    Component *comp = tsu_get(id);
    return comp ? tsu_state(comp) : OHL_ERR_ARG;
}

int ohl_tsu_energy(int id)
{
    Component *comp = tsu_get(id);
    return comp ? tsu_energy(comp) : 0;
}

int ohl_tsu_done(int id)
{
    Component *comp = tsu_get(id);
    return comp ? tsu_done(comp) : OHL_ERR_ARG;
}

int ohl_tsu_cycles(int id)
{
    Component *comp = tsu_get(id);
    return comp ? tsu_cycles(comp) : OHL_ERR_ARG;
}

static Component *fabric_get(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_FABRIC ? comp : NULL;
}

int ohl_fabric_reset(int id)
{
    Component *comp = fabric_get(id);
    return comp && fabric_reset_config(comp) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fabric_set_lut(int id, int tile, int table)
{
    Component *comp = fabric_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fabric_set_lut(comp, tile, (uint16_t)table) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fabric_get_lut(int id, int tile)
{
    Component *comp = fabric_get(id);
    return comp ? (int)fabric_get_lut(comp, tile) : OHL_ERR_ARG;
}

int ohl_fabric_set_lut_in(int id, int tile, int pin, int node)
{
    Component *comp = fabric_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fabric_set_lut_in(comp, tile, pin, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fabric_set_ff_d(int id, int tile, int node)
{
    Component *comp = fabric_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fabric_set_ff_d(comp, tile, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fabric_set_ff_ce(int id, int tile, int node)
{
    Component *comp = fabric_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fabric_set_ff_ce(comp, tile, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fabric_set_ff_clr(int id, int tile, int node)
{
    Component *comp = fabric_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fabric_set_ff_clr(comp, tile, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fabric_set_out(int id, int out_pin, int node)
{
    Component *comp = fabric_get(id);
    if (!comp) return OHL_ERR_ARG;
    return fabric_set_out(comp, out_pin, node) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_fabric_force_ff(int id, int tile, int sig)
{
    Component *comp = fabric_get(id);
    if (!comp || (unsigned)sig > SIG_X) return OHL_ERR_ARG;
    fabric_force_ff(comp, tile, (Signal)sig);
    return OHL_OK;
}

int ohl_fabric_get_ff(int id, int tile)
{
    Component *comp = fabric_get(id);
    return comp ? (int)fabric_get_ff(comp, tile) : OHL_ERR_ARG;
}

int ohl_fabric_node_value(int id, int node)
{
    Component *comp = fabric_get(id);
    return comp ? (int)fabric_node_value(comp, node) : OHL_ERR_ARG;
}

static Component *qpu_get(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_QPU ? comp : NULL;
}

int ohl_qpu_reset(int id)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_reset(c);
    return OHL_OK;
}
int ohl_qpu_set_seed(int id, int seed)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_set_seed(c, (uint32_t)seed);
    return OHL_OK;
}
int ohl_qpu_set_noise(int id, int permille)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_set_noise(c, permille);
    return OHL_OK;
}
int ohl_qpu_gate_h(int id, int qubit)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_gate_h(c, qubit);
    return OHL_OK;
}
int ohl_qpu_gate_x(int id, int qubit)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_gate_x(c, qubit);
    return OHL_OK;
}
int ohl_qpu_gate_z(int id, int qubit)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_gate_z(c, qubit);
    return OHL_OK;
}
int ohl_qpu_gate_rz(int id, int qubit, int angle_index)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_gate_rz(c, qubit, angle_index);
    return OHL_OK;
}
int ohl_qpu_gate_cnot(int id, int control, int target)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_gate_cnot(c, control, target);
    return OHL_OK;
}
int ohl_qpu_apply_encoded(int id, int word)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_apply_encoded(c, (uint16_t)word);
    return OHL_OK;
}
int ohl_qpu_measure(int id)
{
    Component *c = qpu_get(id);
    return c ? qpu_measure(c) : OHL_ERR_ARG;
}
int ohl_qpu_measured(int id)
{
    Component *c = qpu_get(id);
    return c ? qpu_measured(c) : OHL_ERR_ARG;
}
int ohl_qpu_probability_q16(int id, int state)
{
    Component *c = qpu_get(id);
    return c ? qpu_probability_q16(c, state) : OHL_ERR_ARG;
}
int ohl_qpu_bloch_z_q14(int id, int qubit)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    int v = qpu_bloch_z_q14(c, qubit);
    return v + 32768; /* keep non-negative for JS check() wrapper */
}
int ohl_qpu_amplitude(int id, int state, int imag)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    int v = qpu_amplitude(c, state, imag);
    return v + 32768;
}
int ohl_qpu_bell(int id)
{
    Component *c = qpu_get(id);
    return c ? qpu_bell(c) : OHL_ERR_ARG;
}
int ohl_qpu_deutsch_jozsa(int id, int balanced)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    return qpu_deutsch_jozsa(c, balanced);
}
int ohl_qpu_grover2(int id, int marked)
{
    Component *c = qpu_get(id);
    if (!c) return OHL_ERR_ARG;
    qpu_grover2(c, marked);
    return qpu_measured(c);
}
int ohl_qpu_done(int id)
{
    Component *c = qpu_get(id);
    return c ? qpu_done(c) : OHL_ERR_ARG;
}
int ohl_qpu_cycles(int id)
{
    Component *c = qpu_get(id);
    return c ? qpu_cycles(c) : OHL_ERR_ARG;
}

int ohl_cpu16_set_xpu_mask(int id, int mask)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return cpu16_set_xpu_mask(comp, (uint8_t)mask) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_screen_echo(int screen_id, const char *text)
{
    Component *s = component_get(screen_id, 0);
    if (!s || kind_from_component(s) != OHL_K_SCREEN || !text) return OHL_ERR_ARG;
    screen_pull_console(screen_id);
    screen16_feed(s, text, strlen(text));
    return OHL_OK;
}

int ohl_screen_backspace(int screen_id)
{
    Component *s = component_get(screen_id, 0);
    if (!s || kind_from_component(s) != OHL_K_SCREEN) return OHL_ERR_ARG;
    screen_pull_console(screen_id);
    screen16_backspace(s);
    return OHL_OK;
}

int ohl_screen_char_count(int screen_id)
{
    Component *s = component_get(screen_id, 0);
    if (!s || kind_from_component(s) != OHL_K_SCREEN) return OHL_ERR_ARG;
    screen_pull_console(screen_id);
    return (int)screen16_char_count(s);
}

int ohl_reg16_force(int id, uint16_t value)
{
    Component *comp = component_get(id, 0);
    if (!comp || (kind_from_component(comp) != OHL_K_REG16 &&
                  kind_from_component(comp) != OHL_K_IR16)) return OHL_ERR_ARG;
    reg16_force(comp, value);
    return OHL_OK;
}

int ohl_reg16_value(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp || (kind_from_component(comp) != OHL_K_REG16 &&
                  kind_from_component(comp) != OHL_K_IR16)) return OHL_ERR_ARG;
    return (int)reg16_value(comp);
}

int ohl_pc16_force(int id, uint16_t value)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_PC16) return OHL_ERR_ARG;
    pc16_force(comp, value);
    return OHL_OK;
}

int ohl_pc16_value(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_PC16) return OHL_ERR_ARG;
    return (int)pc16_value(comp);
}

int ohl_regfile4x16_force(int id, int reg, uint16_t value)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_REGFILE4X16 ||
        reg < 0 || reg > 3) return OHL_ERR_ARG;
    regfile4x16_force(comp, reg, value);
    return OHL_OK;
}

int ohl_regfile4x16_value(int id, int reg)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_REGFILE4X16 ||
        reg < 0 || reg > 3) return OHL_ERR_ARG;
    return (int)regfile4x16_value(comp, reg);
}

int ohl_cpu16_boot_embedded(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return cpu16_boot_embedded(comp) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_cpu16_load_disk(int id, const char *disk_filename)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16 || !disk_filename)
        return OHL_ERR_ARG;
    return cpu16_load_disk(comp, disk_filename) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_cpu16_write_mem(int id, uint16_t addr, uint16_t value)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return cpu16_write_mem(comp, addr, value) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_cpu16_read_mem(int id, uint16_t addr)
{
    Component *comp = component_get(id, 0);
    uint16_t v = 0;
    if (!comp || kind_from_component(comp) != OHL_K_CPU16 ||
        cpu16_read_mem(comp, addr, &v) != 0) return OHL_ERR_ARG;
    return (int)v;
}

int ohl_cpu16_disk_word(int id, uint16_t index)
{
    Component *comp = component_get(id, 0);
    uint16_t word = 0;
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return cpu16_disk_word(comp, index, &word) == 0 ? (int)word : OHL_ERR_ARG;
}

int ohl_cpu16_set_reg(int id, int reg, uint16_t value)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return cpu16_set_reg(comp, reg, value) == 0 ? OHL_OK : OHL_ERR_ARG;
}

int ohl_cpu16_get_reg(int id, int reg)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16 || reg < 0 || reg > 3)
        return OHL_ERR_ARG;
    return (int)cpu16_get_reg(comp, reg);
}

int ohl_cpu16_step(int id, int count)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16 || count < 0)
        return OHL_ERR_ARG;
    for (int i = 0; i < count; i++)
        if (cpu16_halted(comp)) break;
        else if (cpu16_step_instruction(comp) < 0) return OHL_ERR_STATE;
    return OHL_OK;
}

int ohl_cpu16_halted(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_CPU16
           ? cpu16_halted(comp) : OHL_ERR_ARG;
}
int ohl_cpu16_pc(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_CPU16
           ? (int)cpu16_get_pc(comp) : OHL_ERR_ARG;
}
int ohl_cpu16_out_char(int id)
{
    Component *comp = component_get(id, 0);
    return comp && kind_from_component(comp) == OHL_K_CPU16
           ? (int)cpu16_out_char(comp) : OHL_ERR_ARG;
}
int ohl_cpu16_set_in_char(int id, uint16_t ch)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    cpu16_set_in_char(comp, ch);
    return OHL_OK;
}
int ohl_cpu16_set_stdin(int id, const char *text)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16 || !text) return OHL_ERR_ARG;
    cpu16_set_stdin(comp, text);
    return OHL_OK;
}
int ohl_cpu16_power_on(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    if (cpu16_power_on(comp) != 0) return OHL_ERR_ARG;
    /* Reset attached display cursors to the start of the fresh console */
    for (int j = 1; j <= g_high; j++) {
        if (g_screen_cpu[j] != id) continue;
        g_screen_cursor[j] = 0;
        Component *s = component_get(j, 0);
        if (s && kind_from_component(s) == OHL_K_SCREEN) screen16_clear(s);
    }
    return OHL_OK;
}

int ohl_cpu16_feed_stdin(int id, const char *text)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16 || !text) return OHL_ERR_ARG;
    return cpu16_feed_stdin(comp, text) == 0 ? OHL_OK : OHL_ERR_STATE;
}

int ohl_cpu16_console(int id, char *buf, int cap)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return cpu16_console(comp, buf, cap);
}
int ohl_cpu16_set_trap_handler(int id, int code, uint16_t addr)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return cpu16_set_trap_handler(comp, code, addr) == 0 ? OHL_OK : OHL_ERR_ARG;
}
int ohl_cpu16_cycles(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return (int)cpu16_cycles(comp);
}
int ohl_cpu16_instructions(int id)
{
    Component *comp = component_get(id, 0);
    if (!comp || kind_from_component(comp) != OHL_K_CPU16) return OHL_ERR_ARG;
    return (int)cpu16_instructions(comp);
}

int ohl_demo_adder(int cid)
{
    Circuit *c = mutable_circuit(cid);
    if (!c) return OHL_ERR_HANDLE;
    if (c->n_comps != 0) return OHL_ERR_STATE;
    Adder8 *ad = adder8_build(c, "add");
    adder8_destroy(ad); /* components and wires are owned by the circuit */
    int rc = ohl_api_sync_handles(cid);
    if (rc < 0) return rc;
    if (circuit_settle(c) != 0) return OHL_ERR_LOOP;
    return rc;
}

int ohl_demo_list_json(char *buf, int cap)
{
    return ohl_demo_catalog_json(buf, cap);
}

int ohl_demo_load(int cid, const char *id)
{
    if (!mutable_circuit(cid)) return handle_get(cid, H_VIEW) ? OHL_ERR_STATE : OHL_ERR_HANDLE;
    return ohl_demo_catalog_load(cid, id);
}
