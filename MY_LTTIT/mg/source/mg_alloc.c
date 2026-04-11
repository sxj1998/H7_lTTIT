#include "mg_alloc.h"

#include "heap.h"
#include "math.h"
#include "membit.h"

#include <stdio.h>
#include <stdint.h>

#define MG_MAX_CLASS_BITS 12U
#define MG_MIN_CLASS_BYTES 32U

#define MG_POOL_BLOCKS_SMALL 8U
#define MG_POOL_BLOCKS_MEDIUM 2U
#define MG_POOL_BLOCKS_LARGE 1U

#define MG_BLOCK_THRESHOLD_SMALL 64U
#define MG_BLOCK_THRESHOLD_MED 128U

struct mg_pool_node {
    membit_pool_t pool;
    uint16_t block_count;
    uint16_t block_size;
    struct mg_pool_node *next;
};

struct mg_class {
    struct mg_pool_node *pools;
    size_t block_size;
};

struct mg_block_header {
    membit_pool_t pool;
};

enum mg_region_kind {
    MG_REGION_POOL = 0,
    MG_REGION_BUMP = 1
};

struct mg_bump_state {
    uint8_t *buf;
    size_t cap;
    size_t off;
};

struct mg_region {
    enum mg_region_kind kind;
    uint8_t max_bits;

    union {
        struct {
            struct mg_class classes[MG_MAX_CLASS_BITS + 1U];
        } pool;

        struct mg_bump_state bump;
    } u;
};

static inline uint8_t mg_pool_block_count(size_t block_size)
{
    if (block_size <= MG_BLOCK_THRESHOLD_SMALL) {
        return MG_POOL_BLOCKS_SMALL;
    }
    if (block_size <= MG_BLOCK_THRESHOLD_MED) {
        return MG_POOL_BLOCKS_MEDIUM;
    }
    return MG_POOL_BLOCKS_LARGE;
}

static struct mg_pool_node *mg_pool_node_new(size_t block_size)
{
    uint8_t count;
    membit_pool_t pool;
    struct mg_pool_node *node;

    count = mg_pool_block_count(block_size);
    pool = membit_create((uint16_t)block_size, count);
    if (pool == NULL) {
        return NULL;
    }

    node = heap_malloc(sizeof(*node));
    if (node == NULL) {
        membit_destroy(pool);
        return NULL;
    }

    node->pool = pool;
    node->block_count = count;
    node->block_size = (uint16_t)block_size;
    node->next = NULL;
    return node;
}

mg_region_handle mg_region_create_pool(uint8_t max_class_bits)
{
    struct mg_region *region;
    uint8_t index;

    region = heap_malloc(sizeof(*region));
    if (region == NULL) {
        return NULL;
    }

    if (max_class_bits > MG_MAX_CLASS_BITS) {
        max_class_bits = MG_MAX_CLASS_BITS;
    }

    region->kind = MG_REGION_POOL;
    region->max_bits = max_class_bits;

    for (index = 0U; index <= region->max_bits; index++) {
        region->u.pool.classes[index].pools = NULL;
        region->u.pool.classes[index].block_size = (size_t)1u << index;
    }

    return region;
}

mg_region_handle mg_region_create_bump(size_t cap)
{
    struct mg_region *region;
    uint8_t *buf;

    region = heap_malloc(sizeof(*region));
    if (region == NULL) {
        return NULL;
    }

    buf = heap_malloc(cap);
    if (buf == NULL) {
        heap_free(region);
        return NULL;
    }

    region->kind = MG_REGION_BUMP;
    region->max_bits = 0U;
    region->u.bump.buf = buf;
    region->u.bump.cap = cap;
    region->u.bump.off = 0U;
    return region;
}

static void *mg_region_alloc_class(struct mg_region *region, size_t size)
{
    size_t need;
    uint8_t bits;
    uint8_t level;
    struct mg_class *klass;
    struct mg_pool_node *node;
    void *block;
    struct mg_block_header *header;

    need = size + sizeof(struct mg_block_header);
    bits = next_power_of_two_index_u32((uint32_t)need);
    if (bits > region->max_bits) {
        return NULL;
    }

    for (level = bits; level <= region->max_bits; level++) {
        klass = &region->u.pool.classes[level];
        for (node = klass->pools; node != NULL; node = node->next) {
            block = membit_alloc(node->pool);
            if (block != NULL) {
                header = (struct mg_block_header *)block;
                header->pool = node->pool;
                return (uint8_t *)block + sizeof(*header);
            }
        }
    }

    klass = &region->u.pool.classes[bits];
    node = mg_pool_node_new(klass->block_size);
    if (node == NULL) {
        return NULL;
    }

    node->next = klass->pools;
    klass->pools = node;

    block = membit_alloc(node->pool);
    if (block == NULL) {
        return NULL;
    }

    header = (struct mg_block_header *)block;
    header->pool = node->pool;
    return (uint8_t *)block + sizeof(*header);
}

static void *mg_region_alloc_bump(struct mg_region *region, size_t size)
{
    struct mg_bump_state *bump;

    bump = &region->u.bump;
    size = (size + 3U) & ~(size_t)3U;
    if ((bump->off + size) > bump->cap) {
        return NULL;
    }

    bump->off += size;
    return bump->buf + bump->off - size;
}

void *mg_region_alloc(mg_region_handle region, size_t size)
{
    if ((region == NULL) || (size == 0U)) {
        return NULL;
    }

    if (region->kind == MG_REGION_BUMP) {
        return mg_region_alloc_bump(region, size);
    }

    if (size < MG_MIN_CLASS_BYTES) {
        size = MG_MIN_CLASS_BYTES;
    }
    return mg_region_alloc_class(region, size);
}

void mg_region_reset(mg_region_handle region)
{
    uint8_t index;
    struct mg_pool_node *node;

    if (region == NULL) {
        return;
    }

    if (region->kind == MG_REGION_BUMP) {
        region->u.bump.off = 0U;
        return;
    }

    for (index = 0U; index <= region->max_bits; index++) {
        for (node = region->u.pool.classes[index].pools; node != NULL; node = node->next) {
            membit_reset(node->pool);
        }
    }
}

void mg_region_destroy(mg_region_handle region)
{
    uint8_t index;
    struct mg_pool_node *node;
    struct mg_pool_node *next;

    if (region == NULL) {
        return;
    }

    if (region->kind == MG_REGION_BUMP) {
        if (region->u.bump.buf != NULL) {
            heap_free(region->u.bump.buf);
        }
        heap_free(region);
        return;
    }

    for (index = 0U; index <= region->max_bits; index++) {
        node = region->u.pool.classes[index].pools;
        while (node != NULL) {
            next = node->next;
            membit_destroy(node->pool);
            heap_free(node);
            node = next;
        }
    }

    heap_free(region);
}

void mg_region_print_pools(mg_region_handle region)
{
    uint8_t index;
    unsigned total_all_classes;

    if (region == NULL) {
        return;
    }

    printf("=== MG Region Pools (Full Memory Stats) ===\n");

    if (region->kind == MG_REGION_BUMP) {
        printf("Bump region: cap=%u, used=%u bytes\n",
               (unsigned)region->u.bump.cap,
               (unsigned)region->u.bump.off);
        printf("==========================================\n");
        return;
    }

    total_all_classes = 0U;
    for (index = 0U; index <= region->max_bits; index++) {
        struct mg_class *klass;
        struct mg_pool_node *node;
        unsigned pool_count;
        unsigned total_pool_mem;

        klass = &region->u.pool.classes[index];
        pool_count = 0U;
        total_pool_mem = 0U;

        for (node = klass->pools; node != NULL; node = node->next) {
            unsigned data_mem;
            unsigned header_mem;
            unsigned membit_mem;
            unsigned node_mem;
            unsigned pool_mem;

            data_mem = node->block_count * node->block_size;
            header_mem = node->block_count * sizeof(struct mg_block_header);
            membit_mem = (unsigned)((sizeof(struct membit_pool) + 0x07U) & ~(size_t)0x07U) + data_mem;
            node_mem = sizeof(struct mg_pool_node);
            pool_mem = node_mem + membit_mem + header_mem;

            printf("Class %u (block_size=%u): Pool %u -> blocks=%u, block_size=%u, data=%u, header=%u, membit=%u, node=%u, total=%u bytes\n",
                   (unsigned)index,
                   (unsigned)klass->block_size,
                   pool_count,
                   (unsigned)node->block_count,
                   (unsigned)node->block_size,
                   data_mem,
                   header_mem,
                   membit_mem,
                   node_mem,
                   pool_mem);

            total_pool_mem += pool_mem;
            pool_count++;
        }

        if (pool_count > 0U) {
            printf("Class %u total pools=%u, total_pool_mem=%u bytes\n\n",
                   (unsigned)index,
                   pool_count,
                   total_pool_mem);
            total_all_classes += total_pool_mem;
        }
    }

    printf("MG Region total memory (approx) = %u bytes\n", total_all_classes);
    printf("==========================================\n");
}
