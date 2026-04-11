#include "vfs_port.h"

#include "vfs.h"

#include <stddef.h>

void vfs_port_init(void)
{
    static int initialized = 0;
    struct vnode *node;

    if (initialized != 0) {
        return;
    }

    vfs_init("stm32h750");

    node = vfs_mkdirs("/fs");
    if (node != NULL) {
        vnode_set_remote(node, "stm32h750", "/fs");
    }

    node = vfs_mkdirs("/dev");
    if (node != NULL) {
        vnode_set_remote(node, "stm32h750", "/dev");
    }

    node = vfs_mkdirs("/dev/uart1");
    if (node != NULL) {
        vnode_set_remote(node, "stm32h750", "/uart/1");
    }

    initialized = 1;
}
