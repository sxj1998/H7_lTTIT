#include "mempool.h"

#include "heap.h"
#include "link_list.h"
#include "macro.h"

#define ALIGNMENT_BYTE 0x07U

struct pool_node {
    uint8_t used;
    struct list_node free_node;
    struct pool_node *next;
};

struct pool_head {
    struct pool_node *head;
    struct list_node free_list;
    size_t block_size;
    size_t all_count;
    uint8_t remain_node;
};

static const size_t node_struct_size =
    (sizeof(struct pool_node) + (size_t)ALIGNMENT_BYTE) & ~(size_t)ALIGNMENT_BYTE;

static const size_t head_struct_size =
    (sizeof(struct pool_head) + (size_t)ALIGNMENT_BYTE) & ~(size_t)ALIGNMENT_BYTE;

static void pool_apart(struct pool_head *pool, uint8_t amount, size_t apart_size)
{
    struct pool_node *prev;
    struct pool_node *new_node;

    prev = pool->head;
    new_node = prev;

    while (amount != 0U) {
        new_node = (struct pool_node *)(((size_t)prev) + apart_size);
        new_node->used = 0U;
        list_add_next(&prev->free_node, &new_node->free_node);
        prev->next = new_node;
        prev = new_node;
        amount--;
    }

    new_node->next = NULL;
}

pool_head_handle mem_pool_create(uint16_t size, uint8_t amount)
{
    size_t align_req;
    size_t apart_size;
    uint32_t total_size;
    void *start;
    struct pool_head *pool;
    struct pool_node *first;

    if (amount == 0U) {
        return NULL;
    }

    apart_size = size + node_struct_size;
    if ((apart_size & ALIGNMENT_BYTE) != 0U) {
        align_req = (size_t)ALIGNMENT_BYTE + 1U - (apart_size & ALIGNMENT_BYTE);
        apart_size += align_req;
    }

    total_size = (uint32_t)amount * (uint32_t)apart_size + (uint32_t)head_struct_size;
    start = heap_malloc(total_size);
    if (start == NULL) {
        return NULL;
    }

    pool = (struct pool_head *)start;
    *pool = (struct pool_head){
        .head = (struct pool_node *)((size_t)start + head_struct_size),
        .block_size = size,
        .all_count = amount,
        .remain_node = amount
    };

    pool->head->used = 0U;
    list_node_init(&pool->free_list);

    first = pool->head;
    list_add_next(&pool->free_list, &first->free_node);
    pool_apart(pool, (uint8_t)(amount - 1U), apart_size);

    return pool;
}

void *mem_pool_alloc(pool_head_handle pool)
{
    struct pool_node *node;

    if (pool == NULL) {
        return NULL;
    }

    if (pool->free_list.next == &pool->free_list) {
        return NULL;
    }

    node = container_of(pool->free_list.next, struct pool_node, free_node);
    list_remove(pool->free_list.next);

    if (node->used != 0U) {
        return NULL;
    }

    node->used = 1U;
    pool->remain_node--;
    return (void *)(((uint8_t *)node) + node_struct_size);
}

void mem_pool_free(pool_head_handle pool, void *ptr)
{
    struct pool_node *block;
    struct pool_node *node;
    void *raw;

    if ((pool == NULL) || (ptr == NULL)) {
        return;
    }

    raw = (void *)((size_t)ptr - node_struct_size);
    block = (struct pool_node *)raw;
    block->used = 0U;
    pool->remain_node++;

    node = block->next;
    while ((node != NULL) && (node->used != 0U)) {
        node = node->next;
    }

    if (node != NULL) {
        list_add_prev(&node->free_node, &block->free_node);
    } else {
        list_add_prev(&pool->free_list, &block->free_node);
    }
}

void mem_pool_delete(pool_head_handle pool)
{
    if (pool != NULL) {
        heap_free(pool);
    }
}
