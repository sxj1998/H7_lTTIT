#include "fs.h"

#include "heap.h"

#include <string.h>

struct fs_blkdev *g_bdev = NULL;
struct inode *g_root = NULL;

#define BITS_PER_WORD 32U
#define BLOCK_BITMAP_COUNT (FS_BLOCK_COUNT / BITS_PER_WORD)
#define DINODE_COUNT (FS_BLOCK_SIZE / (sizeof(struct dinode)))
#define INODE_BITMAP_WORDS (((DINODE_COUNT - 1U) / 32U) + 1U)
#define DIR_COUNT_MAX (FS_BLOCK_SIZE / sizeof(struct dirent))
#define PATH_LEN_MAX 64

static uint32_t BlockBitmap[BLOCK_BITMAP_COUNT];
static uint32_t InodeBitmap[INODE_BITMAP_WORDS];
static struct dinode DInodeArray[DINODE_COUNT];
static struct dirent ents[DIR_COUNT_MAX];
static char path_copy[PATH_LEN_MAX];
static char parent_path[PATH_LEN_MAX];
static char filename[PATH_LEN_MAX];

static void bitmap_init(uint32_t *bitmap, uint32_t count)
{
    uint32_t i;

    for (i = 0; i < count; i++) {
        bitmap[i] = ~0U;
    }
}

static void bitmap_set_used(uint32_t *bitmap, uint32_t index)
{
    bitmap[index / BITS_PER_WORD] &= ~(1U << (index % BITS_PER_WORD));
}

static int bitmap_find_free(const uint32_t *bitmap, uint32_t word_count)
{
    uint32_t i;
    uint32_t b;

    for (i = 0; i < word_count; i++) {
        if (bitmap[i] != 0U) {
            for (b = 0; b < BITS_PER_WORD; b++) {
                if ((bitmap[i] & (1U << b)) != 0U) {
                    return (int)(i * BITS_PER_WORD + b);
                }
            }
        }
    }

    return -1;
}

static int block_alloc(void)
{
    int blk;

    blk = bitmap_find_free(BlockBitmap, BLOCK_BITMAP_COUNT);
    if (blk < 0) {
        return -1;
    }

    bitmap_set_used(BlockBitmap, (uint32_t)blk);
    return blk;
}

static int inode_alloc(struct inode **out)
{
    int index;
    int j;
    struct inode *ino;

    index = bitmap_find_free(InodeBitmap, INODE_BITMAP_WORDS);
    if (index < 0) {
        return -1;
    }

    bitmap_set_used(InodeBitmap, (uint32_t)index);
    ino = heap_malloc(sizeof(*ino));
    if (ino == NULL) {
        return -1;
    }

    ino->ino = (uint32_t)index;
    ino->din = DInodeArray[index];
    for (j = 0; j < NDIRECT; j++) {
        ino->din.direct[j] = 0xFFFFFFFFU;
    }
    ino->refcnt = 1U;
    *out = ino;
    return 0;
}

static int inode_free(struct inode *inode)
{
    heap_free(inode);
    return 0;
}

int fs_mount(struct superblock *sb, struct fs_blkdev *bdev)
{
    g_bdev = bdev;
    if (g_bdev->read(g_bdev->ctx, 0U, 0U, sb, sizeof(*sb)) != 0) {
        return -1;
    }
    if (sb->magic != 0x12345678U) {
        return -2;
    }
    if (g_bdev->read(g_bdev->ctx, 1U, 0U, InodeBitmap, sizeof(InodeBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->read(g_bdev->ctx, 2U, 0U, BlockBitmap, sizeof(BlockBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->read(g_bdev->ctx, 3U, 0U, DInodeArray, sizeof(DInodeArray)) != 0) {
        return -1;
    }

    g_root = heap_malloc(sizeof(*g_root));
    if (g_root == NULL) {
        return -1;
    }
    g_root->ino = 0U;
    g_root->refcnt = 1U;
    g_root->din = DInodeArray[0];
    return 0;
}

int fs_unmount(struct superblock *sb)
{
    (void)sb;

    if (g_root != NULL) {
        inode_free(g_root);
        g_root = NULL;
    }
    if ((g_bdev != NULL) && (g_bdev->sync != NULL)) {
        g_bdev->sync(g_bdev->ctx);
    }
    g_bdev = NULL;
    return 0;
}

int fs_format(struct superblock *sb)
{
    uint32_t i;

    bitmap_init(BlockBitmap, BLOCK_BITMAP_COUNT);
    bitmap_init(InodeBitmap, INODE_BITMAP_WORDS);
    memset(DInodeArray, 0xFF, sizeof(DInodeArray));

    sb->magic = 0x12345678U;
    sb->block_size = g_bdev->block_size;
    sb->total_blocks = g_bdev->block_count;
    sb->inode_start = 1U;
    sb->inode_count = sb->block_size / sizeof(struct inode);
    sb->data_start = sb->inode_start + 1U;

    if (g_bdev->erase != NULL) {
        for (i = 0; i < 8U; i++) {
            g_bdev->erase(g_bdev->ctx, i);
        }
    }

    for (i = 0; i < 4U; i++) {
        bitmap_set_used(BlockBitmap, i);
    }

    inode_alloc(&g_root);
    g_root->din.mode = S_IFDIR;
    g_root->din.size = sb->block_size;
    g_root->din.direct[0] = (uint32_t)block_alloc();
    DInodeArray[g_root->ino] = g_root->din;

    memset(ents, 0xFF, sizeof(ents));
    if (g_bdev->erase != NULL) {
        g_bdev->erase(g_bdev->ctx, g_root->din.direct[0]);
    }
    if (g_bdev->write(g_bdev->ctx, g_root->din.direct[0], 0U, ents, sizeof(ents)) != 0) {
        return -1;
    }

    if (g_bdev->write(g_bdev->ctx, 0U, 0U, sb, sizeof(*sb)) != 0) {
        return -1;
    }
    if (g_bdev->write(g_bdev->ctx, 1U, 0U, InodeBitmap, sizeof(InodeBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->write(g_bdev->ctx, 2U, 0U, BlockBitmap, sizeof(BlockBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->write(g_bdev->ctx, 3U, 0U, DInodeArray, sizeof(DInodeArray)) != 0) {
        return -1;
    }

    return 0;
}

int fs_sync(void)
{
    if (g_bdev->write(g_bdev->ctx, 1U, 0U, InodeBitmap, sizeof(InodeBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->write(g_bdev->ctx, 2U, 0U, BlockBitmap, sizeof(BlockBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->write(g_bdev->ctx, 3U, 0U, DInodeArray, sizeof(DInodeArray)) != 0) {
        return -1;
    }
    if (g_bdev->sync != NULL) {
        g_bdev->sync(g_bdev->ctx);
    }
    return 0;
}

static int dir_is_exist(uint32_t blk, char *token, struct dirent *out)
{
    uint32_t i;

    memset(ents, 0, sizeof(ents));
    if (g_bdev->read(g_bdev->ctx, blk, 0U, ents, sizeof(ents)) != 0) {
        return -1;
    }

    for (i = 0; i < DIR_COUNT_MAX; i++) {
        if ((uint8_t)ents[i].name[0] == 0xFFU) {
            continue;
        }
        if (strcmp(ents[i].name, token) == 0) {
            if (out != NULL) {
                memcpy(out, &ents[i], sizeof(*out));
            }
            return 1;
        }
    }

    return 0;
}

static int dir_add_entry(struct inode *dir, const char *name, uint32_t ino, uint8_t type)
{
    uint32_t blk;
    int i;

    blk = dir->din.direct[0];
    if (g_bdev->read(g_bdev->ctx, blk, 0U, ents, sizeof(ents)) != 0) {
        return -1;
    }

    for (i = 0; i < DIR_COUNT_MAX; i++) {
        if ((uint8_t)ents[i].name[0] == 0xFFU) {
            strncpy(ents[i].name, name, NAME_MAX);
            ents[i].name[NAME_MAX - 1] = '\0';
            ents[i].ino = ino;
            ents[i].type = type;
            if ((g_bdev->erase != NULL) && (g_bdev->erase(g_bdev->ctx, blk) != 0)) {
                return -1;
            }
            if (g_bdev->write(g_bdev->ctx, blk, 0U, ents, sizeof(ents)) != 0) {
                return -1;
            }
            return 0;
        }
        if (strcmp(ents[i].name, name) == 0) {
            return -1;
        }
    }

    return -1;
}

static int dir_lookup(struct inode *dir, const char *name, struct dirent *out)
{
    int i;
    uint32_t blk;

    blk = dir->din.direct[0];
    if (g_bdev->read(g_bdev->ctx, blk, 0U, ents, FS_BLOCK_SIZE) != 0) {
        return 0;
    }

    for (i = 0; i < DIR_COUNT_MAX; i++) {
        if ((ents[i].name[0] == '\0') || ((uint8_t)ents[i].name[0] == 0xFFU)) {
            continue;
        }
        if (strcmp(ents[i].name, name) == 0) {
            if (out != NULL) {
                memcpy(out, &ents[i], sizeof(*out));
            }
            return 1;
        }
    }

    return 0;
}

static int fs_lookup_path(const char *path, struct inode **out)
{
    char tmp[PATH_LEN_MAX];
    char *save_ptr;
    char *token;
    struct inode cur;
    struct dirent de;
    struct inode *res;

    if (strcmp(path, "/") == 0) {
        *out = g_root;
        return 0;
    }

    memset(tmp, 0, sizeof(tmp));
    strncpy(tmp, path, PATH_LEN_MAX - 1);
    token = strtok_r(tmp, "/", &save_ptr);

    cur = *g_root;
    while (token != NULL) {
        if (!dir_lookup(&cur, token, &de)) {
            return -1;
        }
        cur.din = DInodeArray[de.ino];
        cur.ino = de.ino;
        token = strtok_r(NULL, "/", &save_ptr);
    }

    if (inode_alloc(&res) < 0) {
        return -1;
    }
    res->ino = cur.ino;
    res->din = cur.din;
    *out = res;
    return 0;
}

int fs_mkdir(const char *path, struct inode **ino)
{
    char *saveptr;
    char *token;
    struct inode cur;
    struct inode parent;
    struct dirent dir;
    struct inode *new_inode;

    if ((path == NULL) || (path[0] == '\0') || (strcmp(path, "/") == 0)) {
        *ino = g_root;
        return 0;
    }

    memset(path_copy, 0, sizeof(path_copy));
    strncpy(path_copy, path, PATH_LEN_MAX - 1);
    token = strtok_r(path_copy, "/", &saveptr);

    cur = *g_root;
    while (token != NULL) {
        int exist;

        parent = cur;
        exist = dir_is_exist(parent.din.direct[0], token, &dir);
        if (exist < 0) {
            return -1;
        }
        if (exist == 1) {
            cur.din = DInodeArray[dir.ino];
            cur.ino = dir.ino;
            token = strtok_r(NULL, "/", &saveptr);
            continue;
        }
        break;
    }

    if (token == NULL) {
        struct inode *res;

        if (inode_alloc(&res) < 0) {
            return -1;
        }
        res->ino = cur.ino;
        res->din = cur.din;
        *ino = res;
        return 0;
    }

    new_inode = NULL;
    while (token != NULL) {
        uint32_t blk;

        if (inode_alloc(&new_inode) < 0) {
            return -1;
        }
        new_inode->din.mode = S_IFDIR;
        new_inode->din.size = FS_BLOCK_SIZE;
        blk = (uint32_t)block_alloc();
        new_inode->din.direct[0] = blk;
        DInodeArray[new_inode->ino] = new_inode->din;

        memset(ents, 0xFF, sizeof(ents));
        if ((g_bdev->erase != NULL) && (g_bdev->erase(g_bdev->ctx, blk) != 0)) {
            return -1;
        }
        if (g_bdev->write(g_bdev->ctx, blk, 0U, ents, sizeof(ents)) != 0) {
            return -1;
        }

        if (dir_add_entry(&parent, token, new_inode->ino, FILE_TYPE_DIR) < 0) {
            return -1;
        }

        parent = *new_inode;
        token = strtok_r(NULL, "/", &saveptr);
    }

    *ino = new_inode;
    return 0;
}

int fs_readdir(const char *path, struct dirent *buf, int max, int *nread)
{
    int count;
    int i;
    struct inode *dir_ino;

    *nread = 0;
    if (fs_lookup_path(path, &dir_ino) < 0) {
        return -1;
    }

    if (g_bdev->read(g_bdev->ctx, dir_ino->din.direct[0], 0U, ents, sizeof(ents)) != 0) {
        if (dir_ino != g_root) {
            heap_free(dir_ino);
        }
        return -1;
    }

    count = 0;
    for (i = 0; (i < DIR_COUNT_MAX) && (count < max); i++) {
        if ((uint8_t)ents[i].name[0] == 0xFFU) {
            continue;
        }
        buf[count++] = ents[i];
    }

    *nread = count;
    if (dir_ino != g_root) {
        heap_free(dir_ino);
    }
    return 0;
}

static void split_path(const char *path, char *parent, char *name)
{
    int len;
    int i;

    len = (int)strlen(path);
    i = len - 1;
    while ((i >= 0) && (path[i] != '/')) {
        i--;
    }

    strncpy(name, path + i + 1, PATH_LEN_MAX - 1);
    name[PATH_LEN_MAX - 1] = '\0';

    if (i <= 0) {
        strcpy(parent, "/");
    } else {
        strncpy(parent, path, (size_t)i);
        parent[i] = '\0';
    }
}

int fs_open(const char *path, int flags, struct inode **out)
{
    struct inode *parent;
    struct dirent dir;
    int exist;

    memset(parent_path, 0, sizeof(parent_path));
    memset(filename, 0, sizeof(filename));
    split_path(path, parent_path, filename);

    if (fs_mkdir(parent_path, &parent) < 0) {
        return -1;
    }

    exist = dir_is_exist(parent->din.direct[0], filename, &dir);
    if (exist < 0) {
        if (parent != g_root) {
            heap_free(parent);
        }
        return -1;
    }

    if (exist == 1) {
        struct inode *node;

        if (((flags & O_EXCL) != 0) && ((flags & O_CREAT) != 0)) {
            if (parent != g_root) {
                heap_free(parent);
            }
            return -1;
        }

        node = heap_malloc(sizeof(*node));
        if (node == NULL) {
            if (parent != g_root) {
                heap_free(parent);
            }
            return -1;
        }
        node->din = DInodeArray[dir.ino];
        node->ino = dir.ino;
        node->refcnt = 1U;
        *out = node;

        if (parent != g_root) {
            heap_free(parent);
        }
        return 0;
    }

    if ((flags & O_CREAT) == 0) {
        if (parent != g_root) {
            heap_free(parent);
        }
        return -1;
    }

    if (inode_alloc(out) < 0) {
        if (parent != g_root) {
            heap_free(parent);
        }
        return -1;
    }

    (*out)->din.mode = S_IFREG;
    (*out)->din.size = 0U;
    (*out)->din.direct[0] = (uint32_t)block_alloc();
    DInodeArray[(*out)->ino] = (*out)->din;

    if (dir_add_entry(parent, filename, (*out)->ino, FILE_TYPE_REG) < 0) {
        inode_free(*out);
        if (parent != g_root) {
            heap_free(parent);
        }
        return -1;
    }

    if (parent != g_root) {
        heap_free(parent);
    }
    return 0;
}

int fs_read(struct inode *inode, uint32_t off, void *buf, uint32_t len)
{
    uint32_t file_size;
    uint8_t *dst;
    uint32_t total;

    file_size = inode->din.size;
    if (off >= file_size) {
        return 0;
    }
    if ((off + len) > file_size) {
        len = file_size - off;
    }

    dst = (uint8_t *)buf;
    total = 0U;
    while (total < len) {
        uint32_t pos;
        uint32_t blk_index;
        uint32_t blk_off;
        uint32_t blkno;
        uint32_t chunk;

        pos = off + total;
        blk_index = pos / FS_BLOCK_SIZE;
        blk_off = pos % FS_BLOCK_SIZE;
        if (blk_index >= NDIRECT) {
            break;
        }

        blkno = inode->din.direct[blk_index];
        if (blkno == 0xFFFFFFFFU) {
            break;
        }

        chunk = FS_BLOCK_SIZE - blk_off;
        if (chunk > (len - total)) {
            chunk = len - total;
        }

        if (g_bdev->read(g_bdev->ctx, blkno, blk_off, dst + total, chunk) != 0) {
            return -1;
        }

        total += chunk;
    }

    return (int)total;
}

int fs_write(struct inode *inode, uint32_t off, const void *buf, uint32_t len)
{
    const uint8_t *src;
    uint32_t total;
    uint32_t old_size;
    uint8_t *block_cache;

    src = (const uint8_t *)buf;
    total = 0U;
    old_size = inode->din.size;
    block_cache = heap_malloc(FS_BLOCK_SIZE);
    if (block_cache == NULL) {
        return -1;
    }

    while (total < len) {
        uint32_t pos;
        uint32_t blk_index;
        uint32_t blk_off;
        uint32_t chunk;
        uint32_t *pblk;

        pos = off + total;
        blk_index = pos / FS_BLOCK_SIZE;
        blk_off = pos % FS_BLOCK_SIZE;
        if (blk_index >= NDIRECT) {
            break;
        }

        pblk = &inode->din.direct[blk_index];
        if (*pblk == 0xFFFFFFFFU) {
            int newblk;

            newblk = block_alloc();
            if (newblk < 0) {
                heap_free(block_cache);
                return -1;
            }
            *pblk = (uint32_t)newblk;
            memset(block_cache, 0, FS_BLOCK_SIZE);
        } else if (g_bdev->read(g_bdev->ctx, *pblk, 0U, block_cache, FS_BLOCK_SIZE) != 0) {
            heap_free(block_cache);
            return -1;
        }

        chunk = FS_BLOCK_SIZE - blk_off;
        if (chunk > (len - total)) {
            chunk = len - total;
        }

        memcpy(block_cache + blk_off, src + total, chunk);
        if ((g_bdev->erase != NULL) && (g_bdev->erase(g_bdev->ctx, *pblk) != 0)) {
            heap_free(block_cache);
            return -1;
        }
        if (g_bdev->write(g_bdev->ctx, *pblk, 0U, block_cache, FS_BLOCK_SIZE) != 0) {
            heap_free(block_cache);
            return -1;
        }

        total += chunk;
    }

    if ((off + total) > old_size) {
        inode->din.size = off + total;
    }
    DInodeArray[inode->ino] = inode->din;
    heap_free(block_cache);
    return (int)total;
}

uint32_t fs_get_size(struct inode *inode)
{
    if (inode == NULL) {
        return 0U;
    }
    return inode->din.size;
}

int fs_truncate(struct inode *inode, uint32_t newsize)
{
    (void)inode;
    (void)newsize;
    return 0;
}

int fs_close(struct inode *inode)
{
    int i;

    if (inode == NULL) {
        return -1;
    }

    if (--inode->refcnt == 0U) {
        heap_free(inode);
    }

    for (i = 1; i < 4; i++) {
        if (g_bdev->erase != NULL) {
            g_bdev->erase(g_bdev->ctx, (uint32_t)i);
        }
    }
    if (g_bdev->write(g_bdev->ctx, 1U, 0U, InodeBitmap, sizeof(InodeBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->write(g_bdev->ctx, 2U, 0U, BlockBitmap, sizeof(BlockBitmap)) != 0) {
        return -1;
    }
    if (g_bdev->write(g_bdev->ctx, 3U, 0U, DInodeArray, sizeof(DInodeArray)) != 0) {
        return -1;
    }

    return 0;
}
