#include "memalloc.h"

#include "link_list.h"
#include "macro.h"
#include "rbtree.h"

#define MIN_SIZE (heap_struct_size << 1U)
#define CONFIG_HEAP (10U * 1024U)
#define ALIGNMENT_BYTE 0x07U

struct heap_node {
    struct list_node link_node;
    struct rb_node iter_node;
    char used;
};

struct xheap {
    struct list_node cache_node;
    size_t all_size;
};

static struct xheap the_heap = {
    .cache_node.next = NULL,
    .cache_node.prev = NULL,
    .all_size = CONFIG_HEAP,
};

static uint8_t all_heap[CONFIG_HEAP];
static const size_t heap_struct_size =
    (sizeof(struct heap_node) + (size_t)ALIGNMENT_BYTE) & ~(size_t)ALIGNMENT_BYTE;
static struct rb_root mem_tree;

void mem_init(void)
{
    struct heap_node *first;
    size_t start;

    rb_root_init(&mem_tree);
    list_node_init(&the_heap.cache_node);

    start = (size_t)all_heap;
    if ((start & ALIGNMENT_BYTE) != 0U) {
        start += ALIGNMENT_BYTE;
        start &= ~(size_t)ALIGNMENT_BYTE;
        the_heap.all_size -= (size_t)(start - (size_t)all_heap);
    }

    first = (struct heap_node *)start;
    list_node_init(&first->link_node);
    list_add_next(&the_heap.cache_node, &first->link_node);

    rb_node_init(&first->iter_node);
    first->iter_node.value = the_heap.all_size;
    first->used = 0;
    rb_insert_node(&mem_tree, &first->iter_node);
}

void *mem_malloc(size_t want)
{
    struct heap_node *use_node;
    struct heap_node *new_node;
    struct rb_node *find;
    size_t align_req;
    size_t block_size;

    if (want == 0U) {
        return NULL;
    }

    want += heap_struct_size;
    if ((want & ALIGNMENT_BYTE) != 0U) {
        align_req = ((size_t)ALIGNMENT_BYTE + 1U) - (want & ALIGNMENT_BYTE);
        want += align_req;
    }

    if (the_heap.cache_node.prev == NULL) {
        mem_init();
    }

    find = mem_tree.last_node;
    if ((find == NULL) || (find->value < want)) {
        return NULL;
    }

    find = rb_first_greater(&mem_tree, want);
    if (find == NULL) {
        return NULL;
    }

    block_size = find->value;
    rb_remove_node(&mem_tree, find);

    use_node = container_of(find, struct heap_node, iter_node);
    use_node->used = 1;

    if ((block_size - want) > MIN_SIZE) {
        new_node = (struct heap_node *)(((uint8_t *)use_node) + want);
        new_node->used = 0;

        use_node->iter_node.value = want;
        list_add_next(&use_node->link_node, &new_node->link_node);

        new_node->iter_node.value = block_size - want;
        rb_insert_node(&mem_tree, &new_node->iter_node);
    }

    the_heap.all_size -= use_node->iter_node.value;
    return (void *)(((uint8_t *)use_node) + heap_struct_size);
}

void mem_free(void *ptr)
{
    struct heap_node *node;
    struct heap_node *adjacent;
    struct heap_node *insert;
    struct list_node *iter;
    uint8_t *raw;

    if (ptr == NULL) {
        return;
    }

    raw = (uint8_t *)ptr - heap_struct_size;
    node = (struct heap_node *)raw;
    node->used = 0;
    the_heap.all_size += node->iter_node.value;
    insert = node;

    iter = node->link_node.next;
    if (iter != &the_heap.cache_node) {
        adjacent = container_of(iter, struct heap_node, link_node);
        if (adjacent->used == 0) {
            list_remove(&adjacent->link_node);
            node->iter_node.value += adjacent->iter_node.value;
            rb_remove_node(&mem_tree, &adjacent->iter_node);
            insert = node;
        }
    }

    iter = node->link_node.prev;
    if (iter != &the_heap.cache_node) {
        adjacent = container_of(iter, struct heap_node, link_node);
        if (adjacent->used == 0) {
            list_remove(&node->link_node);
            adjacent->iter_node.value += node->iter_node.value;
            rb_remove_node(&mem_tree, &adjacent->iter_node);
            insert = adjacent;
        }
    }

    rb_insert_node(&mem_tree, &insert->iter_node);
}
