#include "tcpip_port.h"

#include "buf.h"
#include "heap.h"
#include "macro.h"
#include "queue.h"
#include "schedule.h"
#include "sem.h"

#include <string.h>

typedef struct {
    struct list_node rx_queue;
    semaphore_handle rx_sem;
    uint32_t rx_frames;
    uint32_t tx_frames;
    uint32_t rx_bytes;
    uint32_t tx_bytes;
} tcpip_loopif_private_t;

static ifnet_class *g_loop_ifp;
static tcpip_loopif_private_t g_loop_priv;

static uint32_t tcpip_parse_ipv4(const char *text)
{
    uint32_t value;
    uint32_t acc;
    int part;

    if (text == NULL) {
        return 0U;
    }

    value = 0U;
    acc = 0U;
    part = 0;
    while (*text != '\0') {
        char ch = *text++;

        if ((ch >= '0') && (ch <= '9')) {
            acc = (acc * 10U) + (uint32_t)(ch - '0');
            if (acc > 255U) {
                return 0U;
            }
            continue;
        }

        if ((ch == '.') && (part < 3)) {
            value = (value << 8) | acc;
            acc = 0U;
            part++;
            continue;
        }

        return 0U;
    }

    if (part != 3) {
        return 0U;
    }

    return (value << 8) | acc;
}

static int tcpip_parse_mac(const char *text, uint8_t *mac)
{
    uint32_t byte_value;
    int index;

    if ((text == NULL) || (mac == NULL)) {
        return -1;
    }

    for (index = 0; index < 6; index++) {
        byte_value = 0U;

        while ((*text >= '0') && (*text <= '9')) {
            byte_value = (byte_value << 4) | (uint32_t)(*text - '0');
            text++;
        }

        while ((*text >= 'a') && (*text <= 'f')) {
            byte_value = (byte_value << 4) | (uint32_t)(*text - 'a' + 10);
            text++;
        }

        while ((*text >= 'A') && (*text <= 'F')) {
            byte_value = (byte_value << 4) | (uint32_t)(*text - 'A' + 10);
            text++;
        }

        if (byte_value > 0xFFU) {
            return -1;
        }

        mac[index] = (uint8_t)byte_value;
        if (index < 5) {
            if (*text != ':') {
                return -1;
            }
            text++;
        }
    }

    return (*text == '\0') ? 0 : -1;
}

static int loopif_init(char *ip, char *mac, uint16_t mtu)
{
    uint32_t ipaddr;

    ipaddr = tcpip_parse_ipv4(ip);
    if (ipaddr == 0U) {
        return -1;
    }

    if (tcpip_parse_mac(mac, g_loop_ifp->hwaddr) != 0) {
        return -1;
    }

    list_node_init(&g_loop_priv.rx_queue);
    if (g_loop_priv.rx_sem == NULL) {
        g_loop_priv.rx_sem = semaphore_create(0U);
        if (g_loop_priv.rx_sem == NULL) {
            return -1;
        }
    }

    g_loop_priv.rx_frames = 0U;
    g_loop_priv.tx_frames = 0U;
    g_loop_priv.rx_bytes = 0U;
    g_loop_priv.tx_bytes = 0U;

    g_loop_ifp->ipaddr.addr = ipaddr;
    g_loop_ifp->netmask.addr = tcpip_parse_ipv4("255.255.255.0");
    g_loop_ifp->gw.addr = tcpip_parse_ipv4("0.0.0.0");
    g_loop_ifp->mtu = mtu;
    g_loop_ifp->fd = 0;

    return 0;
}

static struct buf *loopif_input(void)
{
    struct list_node *node;

    if ((g_loop_priv.rx_sem == NULL) ||
        !semaphore_take(g_loop_priv.rx_sem, 1U)) {
        return NULL;
    }

    scheduler_lock();
    node = queue_dequeue(&g_loop_priv.rx_queue);
    scheduler_unlock();
    if (node == NULL) {
        return NULL;
    }

    g_loop_priv.rx_frames++;
    return container_of(node, struct buf, node);
}

static int loopif_output(struct buf *sk)
{
    struct buf *copy;

    if (sk == NULL) {
        return -1;
    }

    copy = buf_get(sk->data_len);
    if (copy == NULL) {
        return -1;
    }

    memcpy(copy->data, sk->data, sk->data_len);
    copy->data_len = sk->data_len;
    copy->data_mes_len = sk->data_len;
    copy->type = sk->type;

    scheduler_lock();
    queue_enqueue(&g_loop_priv.rx_queue, &copy->node);
    scheduler_unlock();

    g_loop_priv.tx_frames++;
    g_loop_priv.tx_bytes += sk->data_len;
    g_loop_priv.rx_bytes += copy->data_len;
    semaphore_release(g_loop_priv.rx_sem);
    return 0;
}

ifnet_class *new_ifnet_class(void)
{
    if (g_loop_ifp == NULL) {
        g_loop_ifp = heap_malloc(sizeof(*g_loop_ifp));
        if (g_loop_ifp == NULL) {
            return NULL;
        }
    }

    memset(g_loop_ifp, 0, sizeof(*g_loop_ifp));
    g_loop_ifp->init = loopif_init;
    g_loop_ifp->input = loopif_input;
    g_loop_ifp->output = loopif_output;
    g_loop_ifp->private = &g_loop_priv;
    return g_loop_ifp;
}
