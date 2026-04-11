#include "fs_port.h"

#include <string.h>

typedef struct {
    uint8_t storage[FS_BLOCK_COUNT][FS_BLOCK_SIZE];
} FsRamCtx;

static FsRamCtx g_fs_ram;
static struct fs_blkdev fs_dev;
extern struct fs_blkdev *g_bdev;

static int fs_bd_read(void *ctx, uint32_t block, uint32_t off, void *buffer, uint32_t size)
{
    FsRamCtx *ram;

    ram = (FsRamCtx *)ctx;
    memcpy(buffer, &ram->storage[block][off], size);
    return FS_ERR_OK;
}

static int fs_bd_write(void *ctx, uint32_t block, uint32_t off, const void *buffer, uint32_t size)
{
    FsRamCtx *ram;

    ram = (FsRamCtx *)ctx;
    memcpy(&ram->storage[block][off], buffer, size);
    return FS_ERR_OK;
}

static int fs_bd_erase(void *ctx, uint32_t block)
{
    FsRamCtx *ram;

    ram = (FsRamCtx *)ctx;
    memset(&ram->storage[block][0], 0xFF, FS_BLOCK_SIZE);
    return FS_ERR_OK;
}

static int fs_bd_sync(void *ctx)
{
    (void)ctx;
    return FS_ERR_OK;
}

void fs_port_init(void)
{
    uint32_t i;

    memset(&fs_dev, 0, sizeof(fs_dev));
    for (i = 0; i < FS_BLOCK_COUNT; i++) {
        memset(&g_fs_ram.storage[i][0], 0xFF, FS_BLOCK_SIZE);
    }

    fs_dev.ctx = &g_fs_ram;
    fs_dev.read = fs_bd_read;
    fs_dev.write = fs_bd_write;
    fs_dev.erase = fs_bd_erase;
    fs_dev.sync = fs_bd_sync;
    fs_dev.read_size = FS_READ_SIZE;
    fs_dev.prog_size = FS_PROG_SIZE;
    fs_dev.block_size = FS_BLOCK_SIZE;
    fs_dev.block_count = FS_BLOCK_COUNT;
    g_bdev = &fs_dev;
}

int fs_port_mount(struct superblock *sb)
{
    int err;

    err = fs_mount(sb, &fs_dev);
    if (err != 0) {
        err = fs_format(sb);
        if (err != 0) {
            return err;
        }
        err = fs_mount(sb, &fs_dev);
    }
    return err;
}

void fs_port_deinit(struct superblock *sb)
{
    fs_unmount(sb);
}
