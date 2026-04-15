#include "lttit_demo.h"

#include "hashmap.h"
#include "fs.h"
#include "fs_port.h"
#include "link_list.h"
#include "heap.h"
#include "membit.h"
#include "memalloc.h"
#include "mempool.h"
#include "mg_alloc.h"
#include "prefix.h"
#include "pttree.h"
#include "queue.h"
#include "radix.h"
#include "rbtree.h"
#include "stack.h"
#include "vfs.h"
#include "vfs_port.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    struct list_node node;
    uint32_t value;
} DemoNode;

typedef struct {
    uint32_t hits;
} PrefixIterArg;

static LTTIT_DemoResult g_last_demo_result;

static DemoNode *DemoNode_FromList(struct list_node *node)
{
    return (DemoNode *)((char *)node - offsetof(DemoNode, node));
}

static int PrefixIterCount(const char *key, void *value, void *arg)
{
    PrefixIterArg *iter_arg = (PrefixIterArg *)arg;

    (void)key;
    (void)value;
    iter_arg->hits++;
    return 0;
}

static void LTTIT_Demo_RunFs(LTTIT_DemoResult *result)
{
    struct superblock sb;
    struct inode *dir_ino;
    struct inode *file_ino;
    struct dirent entries[8];
    char read_buf[32];
    const char payload[] = "hello fs";
    int nread;
    int read_len;

    result->fs_passed = 0U;
    result->fs_entries = 0U;

    fs_port_init();
    if (fs_port_mount(&sb) != 0) {
        return;
    }

    if (fs_mkdir("/dir1", &dir_ino) != 0) {
        fs_port_deinit(&sb);
        return;
    }
    if (dir_ino != NULL) {
        fs_close(dir_ino);
    }

    if (fs_open("/dir1/test.txt", O_CREAT | O_RDWR, &file_ino) != 0) {
        fs_port_deinit(&sb);
        return;
    }
    if (fs_write(file_ino, 0U, payload, (uint32_t)(sizeof(payload) - 1U)) < 0) {
        fs_close(file_ino);
        fs_port_deinit(&sb);
        return;
    }
    fs_close(file_ino);

    if (fs_open("/dir1/test.txt", O_RDONLY, &file_ino) != 0) {
        fs_port_deinit(&sb);
        return;
    }
    memset(read_buf, 0, sizeof(read_buf));
    read_len = fs_read(file_ino, 0U, read_buf, sizeof(read_buf) - 1U);
    fs_close(file_ino);

    if (fs_readdir("/dir1", entries, 8, &nread) != 0) {
        fs_port_deinit(&sb);
        return;
    }

    result->fs_entries = (uint32_t)nread;
    result->fs_passed = (uint8_t)(
        (read_len == (int)(sizeof(payload) - 1U)) &&
        (strcmp(read_buf, payload) == 0) &&
        (nread == 1) &&
        (strcmp(entries[0].name, "test.txt") == 0));

    fs_port_deinit(&sb);
}

static void LTTIT_Demo_RunVfs(LTTIT_DemoResult *result)
{
    struct superblock sb;
    struct vnode *fs_node;
    struct vnode *fs_child_node;
    struct vnode *uart_node;
    const char payload[] = "hello vfs";
    char read_buf[32];
    char dump_buf[128];
    struct vfs_dump_ctx dump_ctx;
    int fd;
    int read_len;
    int dump_len;

    result->vfs_passed = 0U;
    result->vfs_entries = 0U;

    memset(dump_buf, 0, sizeof(dump_buf));
    memset(read_buf, 0, sizeof(read_buf));
    fs_port_init();
    if (fs_port_mount(&sb) != 0) {
        return;
    }
    vfs_port_init();

    fs_node = vfs_walk("/fs");
    fs_child_node = vfs_walk("/fs/demo/vfs.txt");
    uart_node = vfs_walk("/dev/uart1");

    fd = vfs_open("/fs/demo/vfs.txt", O_CREAT | O_RDWR);
    if (fd < 0) {
        fs_port_deinit(&sb);
        return;
    }
    if (vfs_write(fd, payload, (int)(sizeof(payload) - 1U)) != (int)(sizeof(payload) - 1U)) {
        vfs_close(fd);
        fs_port_deinit(&sb);
        return;
    }
    if (vfs_close(fd) != 0) {
        fs_port_deinit(&sb);
        return;
    }

    fd = vfs_open("/fs/demo/vfs.txt", O_RDONLY);
    if (fd < 0) {
        fs_port_deinit(&sb);
        return;
    }
    read_len = vfs_read(fd, read_buf, (int)(sizeof(read_buf) - 1U));
    if (vfs_close(fd) != 0) {
        fs_port_deinit(&sb);
        return;
    }

    dump_ctx.buf = dump_buf;
    dump_ctx.len = (int)sizeof(dump_buf);
    dump_ctx.pos = 0;
    dump_len = vfs_dump(&dump_ctx);

    if (dump_len > 0) {
        if (strstr(dump_buf, "fs -> stm32h750:/fs") != NULL) {
            result->vfs_entries++;
        }
        if (strstr(dump_buf, "dev/uart1 -> stm32h750:/uart/1") != NULL) {
            result->vfs_entries++;
        }
    }

    result->vfs_passed = (uint8_t)(
        (fs_node != NULL) &&
        (fs_child_node == fs_node) &&
        (uart_node != NULL) &&
        (read_len == (int)(sizeof(payload) - 1U)) &&
        (strcmp(read_buf, payload) == 0) &&
        (result->vfs_entries == 2U));

    fs_port_deinit(&sb);
}

static void LTTIT_Demo_RunMg(LTTIT_DemoResult *result)
{
    struct heap_stats heap_before;
    struct heap_stats heap_after;
    membit_pool_t membit_pool;
    void *bit_a;
    void *bit_b;
    void *bit_c;
    void *bit_d;
    void *bit_e;
    pool_head_handle mem_pool;
    void *pool_a;
    void *pool_b;
    void *pool_c;
    void *pool_d;
    void *mem_a;
    void *mem_b;
    void *mem_c;
    mg_region_handle pool_region;
    mg_region_handle bump_region;
    void *region_a;
    void *region_b;
    void *region_c;
    void *bump_a;
    void *bump_b;
    void *bump_c;

    heap_before = heap_get_stats();
    result->mg_heap_before = (uint32_t)heap_before.remain_size;
    result->mg_heap_after = 0U;
    result->mg_bump_used = 0U;
    result->membit_passed = 0U;
    result->mempool_passed = 0U;
    result->memalloc_passed = 0U;
    result->mg_pool_passed = 0U;
    result->mg_bump_passed = 0U;
    result->mg_passed = 0U;

    membit_pool = membit_create(16U, 4U);
    bit_a = membit_alloc(membit_pool);
    bit_b = membit_alloc(membit_pool);
    bit_c = membit_alloc(membit_pool);
    bit_d = membit_alloc(membit_pool);
    bit_e = membit_alloc(membit_pool);
    membit_free(membit_pool, bit_b);
    bit_e = membit_alloc(membit_pool);
    result->membit_passed = (uint8_t)(
        (membit_pool != NULL) &&
        (bit_a != NULL) &&
        (bit_b != NULL) &&
        (bit_c != NULL) &&
        (bit_d != NULL) &&
        (bit_e == bit_b));
    membit_destroy(membit_pool);

    mem_pool = mem_pool_create(24U, 3U);
    pool_a = mem_pool_alloc(mem_pool);
    pool_b = mem_pool_alloc(mem_pool);
    pool_c = mem_pool_alloc(mem_pool);
    pool_d = mem_pool_alloc(mem_pool);
    mem_pool_free(mem_pool, pool_b);
    pool_d = mem_pool_alloc(mem_pool);
    result->mempool_passed = (uint8_t)(
        (mem_pool != NULL) &&
        (pool_a != NULL) &&
        (pool_b != NULL) &&
        (pool_c != NULL) &&
        (pool_d == pool_b));
    mem_pool_delete(mem_pool);

    mem_a = mem_malloc(64U);
    mem_b = mem_malloc(128U);
    mem_free(mem_a);
    mem_free(mem_b);
    mem_c = mem_malloc(96U);
    result->memalloc_passed = (uint8_t)(
        (mem_a != NULL) &&
        (mem_b != NULL) &&
        (mem_c != NULL));
    mem_free(mem_c);

    pool_region = mg_region_create_pool(8U);
    region_a = mg_region_alloc(pool_region, 20U);
    region_b = mg_region_alloc(pool_region, 70U);
    mg_region_reset(pool_region);
    region_c = mg_region_alloc(pool_region, 20U);
    result->mg_pool_passed = (uint8_t)(
        (pool_region != NULL) &&
        (region_a != NULL) &&
        (region_b != NULL) &&
        (region_c != NULL));
    mg_region_destroy(pool_region);

    bump_region = mg_region_create_bump(32U);
    bump_a = mg_region_alloc(bump_region, 12U);
    bump_b = mg_region_alloc(bump_region, 20U);
    bump_c = mg_region_alloc(bump_region, 4U);
    result->mg_bump_used = (uint32_t)((bump_a != NULL) + (bump_b != NULL) + (bump_c != NULL));
    result->mg_bump_passed = (uint8_t)(
        (bump_region != NULL) &&
        (bump_a != NULL) &&
        (bump_b != NULL) &&
        (bump_c == NULL));
    mg_region_reset(bump_region);
    bump_c = mg_region_alloc(bump_region, 32U);
    result->mg_bump_passed = (uint8_t)(result->mg_bump_passed != 0U && (bump_c != NULL));
    mg_region_destroy(bump_region);

    heap_after = heap_get_stats();
    result->mg_heap_after = (uint32_t)heap_after.remain_size;
    result->mg_passed = (uint8_t)(
        (result->membit_passed != 0U) &&
        (result->mempool_passed != 0U) &&
        (result->memalloc_passed != 0U) &&
        (result->mg_pool_passed != 0U) &&
        (result->mg_bump_passed != 0U) &&
        (result->mg_heap_before == result->mg_heap_after));
}

void LTTIT_Demo_Run(LTTIT_DemoResult *result)
{
    struct list_node queue_head;
    struct list_node stack_head;
    DemoNode nodes[3];
    struct list_node *item;
    struct hashmap map;
    struct prefix_map prefix_map;
    PrefixIterArg prefix_iter = {0};
    struct rb_root rb_root;
    struct rb_node rb_nodes[3];
    struct rb_node *rb_item;
    struct radix_tree_root radix_root;
    struct trie_node *trie_root;
    struct route_entry *route;

    nodes[0].value = 1U;
    nodes[1].value = 2U;
    nodes[2].value = 3U;

    result->passed = 0U;
    result->queue_passed = 0U;
    result->stack_passed = 0U;
    result->hashmap_passed = 0U;
    result->prefix_passed = 0U;
    result->rbtree_passed = 0U;
    result->radix_passed = 0U;
    result->pttree_passed = 0U;
    result->queue_sum = 0U;
    result->stack_sum = 0U;
    result->prefix_hits = 0U;
    result->rbtree_sum = 0U;
    result->radix_value = 0U;
    result->pttree_value = 0U;
    result->membit_passed = 0U;
    result->mempool_passed = 0U;
    result->memalloc_passed = 0U;
    result->mg_pool_passed = 0U;
    result->mg_bump_passed = 0U;
    result->mg_passed = 0U;
    result->fs_passed = 0U;
    result->vfs_passed = 0U;
    result->mg_heap_before = 0U;
    result->mg_heap_after = 0U;
    result->mg_bump_used = 0U;
    result->fs_entries = 0U;
    result->vfs_entries = 0U;

    list_node_init(&queue_head);
    list_node_init(&stack_head);
    list_node_init(&nodes[0].node);
    list_node_init(&nodes[1].node);
    list_node_init(&nodes[2].node);

    queue_enqueue(&queue_head, &nodes[0].node);
    queue_enqueue(&queue_head, &nodes[1].node);
    queue_enqueue(&queue_head, &nodes[2].node);

    item = queue_dequeue(&queue_head);
    if (item != NULL) {
        result->queue_sum += DemoNode_FromList(item)->value;
    }
    item = queue_dequeue(&queue_head);
    if (item != NULL) {
        result->queue_sum += DemoNode_FromList(item)->value;
    }
    item = queue_dequeue(&queue_head);
    if (item != NULL) {
        result->queue_sum += DemoNode_FromList(item)->value;
    }
    result->queue_passed = (uint8_t)(result->queue_sum == 6U);

    list_node_init(&nodes[0].node);
    list_node_init(&nodes[1].node);
    list_node_init(&nodes[2].node);

    stack_push(&stack_head, &nodes[0].node);
    stack_push(&stack_head, &nodes[1].node);
    stack_push(&stack_head, &nodes[2].node);

    item = stack_pop(&stack_head);
    if (item != NULL) {
        result->stack_sum += DemoNode_FromList(item)->value;
    }
    item = stack_pop(&stack_head);
    if (item != NULL) {
        result->stack_sum += DemoNode_FromList(item)->value;
    }
    item = stack_pop(&stack_head);
    if (item != NULL) {
        result->stack_sum += DemoNode_FromList(item)->value;
    }
    result->stack_passed = (uint8_t)(result->stack_sum == 6U);

    hashmap_init(&map, 8U, HASHMAP_KEY_STRING);
    hashmap_put(&map, (void *)"alpha", (void *)(uintptr_t)11U);
    hashmap_put(&map, (void *)"beta", (void *)(uintptr_t)22U);
    result->hashmap_passed = (uint8_t)(
        ((uint32_t)(uintptr_t)hashmap_get(&map, (void *)"alpha") == 11U) &&
        ((uint32_t)(uintptr_t)hashmap_get(&map, (void *)"beta") == 22U) &&
        (hashmap_contains(&map, (void *)"alpha") != 0) &&
        (hashmap_remove(&map, (void *)"alpha") != 0) &&
        (hashmap_contains(&map, (void *)"alpha") == 0));
    hashmap_destroy(&map);

    prefix_map_init(&prefix_map);
    prefix_map_set(&prefix_map, "abc", (void *)(uintptr_t)1U);
    prefix_map_set(&prefix_map, "abd", (void *)(uintptr_t)2U);
    prefix_map_set(&prefix_map, "xyz", (void *)(uintptr_t)3U);
    prefix_map_iter_prefix(&prefix_map, "ab", PrefixIterCount, &prefix_iter);
    result->prefix_hits = prefix_iter.hits;
    result->prefix_passed = (uint8_t)(
        ((uint32_t)(uintptr_t)prefix_map_get(&prefix_map, "abd") == 2U) &&
        (result->prefix_hits == 2U) &&
        (prefix_map_del(&prefix_map, "abc") != 0) &&
        (prefix_map_get(&prefix_map, "abc") == NULL));
    prefix_map_clear(&prefix_map);

    rb_root_init(&rb_root);
    rb_node_init(&rb_nodes[0]);
    rb_node_init(&rb_nodes[1]);
    rb_node_init(&rb_nodes[2]);
    rb_nodes[0].value = 10U;
    rb_nodes[1].value = 5U;
    rb_nodes[2].value = 20U;
    rb_insert_node(&rb_root, &rb_nodes[0]);
    rb_insert_node(&rb_root, &rb_nodes[1]);
    rb_insert_node(&rb_root, &rb_nodes[2]);
    rb_item = rb_first(&rb_root);
    while (rb_item != NULL) {
        result->rbtree_sum += rb_item->value;
        rb_item = rb_next(rb_item);
    }
    result->rbtree_passed = (uint8_t)(
        (rb_root.count == 3U) &&
        (rb_first(&rb_root)->value == 5U) &&
        (rb_last(&rb_root)->value == 20U) &&
        (rb_first_greater(&rb_root, 9U)->value == 10U) &&
        (result->rbtree_sum == 35U));

    radix_tree_init(&radix_root);
    radix_tree_insert(&radix_root, 1U, (void *)(uintptr_t)101U);
    radix_tree_insert(&radix_root, 33U, (void *)(uintptr_t)202U);
    result->radix_value = (uint32_t)(uintptr_t)radix_tree_lookup(&radix_root, 33U);
    result->radix_passed = (uint8_t)(
        (result->radix_value == 202U) &&
        ((uint32_t)(uintptr_t)radix_tree_lookup_upper_bound(&radix_root, 2U) == 202U) &&
        ((uint32_t)(uintptr_t)radix_tree_delete(&radix_root, 1U) == 101U) &&
        (radix_tree_lookup(&radix_root, 1U) == NULL));

    trie_root = trie_create();
    trie_insert(trie_root, 0xC0A80000U, 0xFFFF0000U, (void *)(uintptr_t)1U);
    trie_insert(trie_root, 0xC0A80100U, 0xFFFFFF00U, (void *)(uintptr_t)2U);
    route = trie_lookup(trie_root, 0xC0A80163U);
    if (route != NULL) {
        result->pttree_value = (uint32_t)(uintptr_t)route->next_hop;
    }
    result->pttree_passed = (uint8_t)(
        (route != NULL) &&
        (result->pttree_value == 2U) &&
        ((uint32_t)(uintptr_t)trie_lookup(trie_root, 0xC0A80201U)->next_hop == 1U) &&
        (trie_delete(trie_root, 0xC0A80100U, 0xFFFFFF00U) == 0) &&
        ((uint32_t)(uintptr_t)trie_lookup(trie_root, 0xC0A80163U)->next_hop == 1U));
    trie_destroy(trie_root);

    LTTIT_Demo_RunMg(result);
    LTTIT_Demo_RunFs(result);
    LTTIT_Demo_RunVfs(result);

    result->passed = (uint8_t)(
        (result->queue_passed != 0U) &&
        (result->stack_passed != 0U) &&
        (result->hashmap_passed != 0U) &&
        (result->prefix_passed != 0U) &&
        (result->rbtree_passed != 0U) &&
        (result->radix_passed != 0U) &&
        (result->pttree_passed != 0U) &&
        (result->mg_passed != 0U) &&
        (result->fs_passed != 0U) &&
        (result->vfs_passed != 0U));

    g_last_demo_result = *result;
}

const LTTIT_DemoResult *LTTIT_Demo_GetLastResult(void)
{
    return &g_last_demo_result;
}
