#include "scheduler.h"

#include <stdlib.h>

int circuit_schedule(Circuit *c); /* implemented here */

int scheduler_topo_order(Circuit *c)
{
    if (!c) return -1;
    size_t n = c->n_comps;
    size_t *indeg = calloc(n ? n : 1, sizeof(*indeg));
    size_t *queue = calloc(n ? n : 1, sizeof(*queue));
    size_t **adj   = calloc(n ? n : 1, sizeof(*adj));
    size_t *adj_n  = calloc(n ? n : 1, sizeof(*adj_n));
    size_t *adj_cap = calloc(n ? n : 1, sizeof(*adj_cap));
    size_t *order  = calloc(n ? n : 1, sizeof(*order));
    if (!indeg || !queue || !adj || !adj_n || !adj_cap || !order) abort();

    int rc = 0;
    size_t head = 0, tail = 0, n_order = 0;

    for (size_t i = 0; i < n; i++) {
        for (size_t j = 0; j < c->n_wires; j++) {
            if (c->wires[j].dst != c->comps[i]) continue;
            size_t src_idx = 0;
            while (c->comps[src_idx] != c->wires[j].src) src_idx++;
            /* Sequential outputs are stable during combinational settling. */
            if (component_is_sequential(c->comps[src_idx])) continue;
            indeg[i]++;
            if (adj_n[src_idx] == adj_cap[src_idx]) {
                adj_cap[src_idx] = adj_cap[src_idx] ? adj_cap[src_idx] * 2 : 4;
                adj[src_idx] = realloc(adj[src_idx], adj_cap[src_idx] * sizeof(*adj[src_idx]));
                if (!adj[src_idx]) abort();
            }
            adj[src_idx][adj_n[src_idx]++] = i;
        }
        if (indeg[i] == 0) queue[tail++] = i;
    }

    while (head < tail) {
        size_t idx = queue[head++];
        order[n_order++] = idx;
        for (size_t k = 0; k < adj_n[idx]; k++) {
            size_t next = adj[idx][k];
            if (--indeg[next] == 0) queue[tail++] = next;
        }
    }

    if (n_order != n) {
        rc = -1; /* combinational loop */
    } else {
        free(c->order);
        c->order = order;
        c->n_order = n_order;
        order = NULL;
    }

    free(order);
    for (size_t i = 0; i < n; i++) free(adj[i]);
    free(adj); free(adj_n); free(adj_cap); free(indeg); free(queue);
    return rc;
}

int circuit_schedule(Circuit *c)
{
    return scheduler_topo_order(c);
}
