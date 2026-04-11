#ifndef LTTIT_DEMO_H
#define LTTIT_DEMO_H

#include <stdint.h>

typedef struct {
    uint8_t passed;
    uint8_t queue_passed;
    uint8_t stack_passed;
    uint8_t hashmap_passed;
    uint8_t prefix_passed;
    uint8_t rbtree_passed;
    uint8_t radix_passed;
    uint8_t pttree_passed;
    uint8_t membit_passed;
    uint8_t mempool_passed;
    uint8_t memalloc_passed;
    uint8_t mg_pool_passed;
    uint8_t mg_bump_passed;
    uint8_t mg_passed;
    uint8_t fs_passed;
    uint8_t vfs_passed;
    uint32_t queue_sum;
    uint32_t stack_sum;
    uint32_t prefix_hits;
    uint32_t rbtree_sum;
    uint32_t radix_value;
    uint32_t pttree_value;
    uint32_t mg_heap_before;
    uint32_t mg_heap_after;
    uint32_t mg_bump_used;
    uint32_t fs_entries;
    uint32_t vfs_entries;
} LTTIT_DemoResult;

void LTTIT_Demo_Run(LTTIT_DemoResult *result);
const LTTIT_DemoResult *LTTIT_Demo_GetLastResult(void);

#endif
