#include "vfs.h"

#include "heap.h"

#include <stdio.h>
#include <string.h>

struct vfs g_vfs;

static char *vfs_strdup(const char *src)
{
    size_t len;
    char *dst;

    if (src == NULL) {
        return NULL;
    }

    len = strlen(src) + 1U;
    dst = heap_malloc((uint32_t)len);
    if (dst == NULL) {
        return NULL;
    }

    memcpy(dst, src, len);
    return dst;
}

static void vfs_free_str(char **str)
{
    if ((str != NULL) && (*str != NULL)) {
        heap_free(*str);
        *str = NULL;
    }
}

static const char *normalize_path(const char *path)
{
    while ((path != NULL) && (*path == '/')) {
        path++;
    }
    return path;
}

struct vnode *vnode_create(void)
{
    struct vnode *n;

    n = heap_malloc(sizeof(*n));
    if (n == NULL) {
        return NULL;
    }
    n->ops = NULL;
    n->owner_name = NULL;
    n->remote_path = NULL;
    return n;
}

void vnode_set_ops(struct vnode *n, struct vfs_ops *ops)
{
    if (n != NULL) {
        n->ops = ops;
    }
}

void vnode_set_remote(struct vnode *n, const char *owner_name, const char *remote_path)
{
    if (n == NULL) {
        return;
    }

    vfs_free_str(&n->owner_name);
    vfs_free_str(&n->remote_path);
    n->owner_name = vfs_strdup(owner_name);
    n->remote_path = vfs_strdup(remote_path);
}

void vfs_init(const char *local_name)
{
    prefix_map_init(&g_vfs.tree);
    g_vfs.local_name = vfs_strdup(local_name);
}

struct vnode *vfs_walk(const char *path)
{
    const char *p;

    p = normalize_path(path);
    if (p == NULL) {
        return NULL;
    }
    return prefix_map_get(&g_vfs.tree, p);
}

struct vnode *vfs_mkdirs(const char *path)
{
    const char *p;
    struct vnode *n;

    p = normalize_path(path);
    if (p == NULL) {
        return NULL;
    }

    n = prefix_map_get(&g_vfs.tree, p);
    if (n != NULL) {
        return n;
    }

    n = vnode_create();
    if (n == NULL) {
        return NULL;
    }
    if (prefix_map_set(&g_vfs.tree, p, n) < 0) {
        heap_free(n);
        return NULL;
    }
    return n;
}

static int dump_cb(const char *key, void *value, void *arg)
{
    struct vfs_dump_ctx *c;
    struct vnode *node;
    const char *owner;
    const char *remote;
    int left;
    int n;

    (void)value;

    c = (struct vfs_dump_ctx *)arg;
    node = (struct vnode *)value;
    owner = ((node != NULL) && (node->owner_name != NULL)) ? node->owner_name : "-";
    remote = ((node != NULL) && (node->remote_path != NULL)) ? node->remote_path : "-";
    if (c->pos >= c->len) {
        return -1;
    }

    left = c->len - c->pos;
    n = snprintf(c->buf + c->pos, (size_t)left, "%s -> %s:%s\r\n", key, owner, remote);
    if ((n <= 0) || (n >= left)) {
        return -1;
    }
    c->pos += n;
    return 0;
}

int vfs_dump(struct vfs_dump_ctx *ctx)
{
    prefix_map_iter(&g_vfs.tree, dump_cb, ctx);
    return ctx->pos;
}
