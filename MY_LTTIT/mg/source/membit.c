#include "membit.h"
#include "heap.h"

#define ALIGN_BYTE 0x07U

static const size_t head_size =
    (sizeof(struct membit_pool) + ALIGN_BYTE) & ~(size_t)ALIGN_BYTE;

static inline uint8_t lowbit_index(uint32_t value)
{
    return (uint8_t)__builtin_ctz(value);
}

membit_pool_t membit_create(uint16_t size, uint8_t count)
{
    struct membit_pool *pool;
    size_t total;

    if ((size & ALIGN_BYTE) != 0U) {
        size += ALIGN_BYTE;
        size &= (uint16_t)~ALIGN_BYTE;
    }

    if (count > 32U) {
        count = 32U;
    }

    total = head_size + (size_t)size * count;
    pool = heap_malloc(total);
    if (pool == NULL) {
        return NULL;
    }

    pool->block_size = size;
    pool->count = count;
    pool->bitmask = (count == 32U) ? 0xFFFFFFFFu : ((1u << count) - 1u);
    return pool;
}

void *membit_alloc(membit_pool_t pool)
{
    uint8_t index;
    uint8_t *base;

    if ((pool == NULL) || (pool->bitmask == 0U)) {
        return NULL;
    }

    index = lowbit_index(pool->bitmask);
    pool->bitmask &= ~(1u << index);

    base = (uint8_t *)pool + head_size;
    return base + pool->block_size * index;
}

void membit_free(membit_pool_t pool, void *addr)
{
    size_t offset;
    uint8_t index;

    if ((pool == NULL) || (addr == NULL)) {
        return;
    }

    offset = (size_t)addr - ((size_t)pool + head_size);
    index = (uint8_t)(offset / pool->block_size);
    pool->bitmask |= (1u << index);
}

void membit_destroy(membit_pool_t pool)
{
    if (pool != NULL) {
        heap_free(pool);
    }
}

void membit_reset(membit_pool_t pool)
{
    if (pool == NULL) {
        return;
    }

    if (pool->count == 32U) {
        pool->bitmask = 0xFFFFFFFFu;
    } else {
        pool->bitmask = (1u << pool->count) - 1u;
    }
}
