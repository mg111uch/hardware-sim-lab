#ifndef OHL_DEMOS_H
#define OHL_DEMOS_H

#include <stddef.h>

typedef struct {
    const char *id;
    const char *label;
} OhlDemo;

/* Built-in circuit diagrams built from OHL components. */
const OhlDemo *ohl_demo_list(size_t *count);
int ohl_demo_catalog_json(char *buf, int cap);
int ohl_demo_catalog_load(int cid, const char *id);

#endif
