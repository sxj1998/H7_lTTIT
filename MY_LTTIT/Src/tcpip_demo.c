#include "tcpip_demo.h"

#include "buf.h"
#include "litterTCP.h"
#include "tcpip_port.h"

#include "heap.h"
#include "link_list.h"

#include <stdio.h>
#include <string.h>

extern struct arp_cache AcHead;

static const char kTcpIpLocalIp[] = "192.168.50.2";
static const char kTcpIpLocalMac[] = "02:12:34:56:78:9a";
static const uint16_t kTcpIpMtu = 1460U;

static ifnet_class *g_ifp;
static struct tcpip_demo_snapshot g_tcpip_snapshot;

static uint32_t tcpip_parse_ipv4(const char *text);
static void tcpip_seed_self_arp(void);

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

static void tcpip_seed_self_arp(void)
{
    struct arp_cache *entry;

    entry = heap_malloc(sizeof(*entry));
    if (entry == NULL) {
        return;
    }

    memset(entry, 0, sizeof(*entry));
    list_node_init(&entry->node);
    entry->ipaddr = g_ifp->ipaddr.addr;
    memcpy(entry->hwaddr, g_ifp->hwaddr, sizeof(entry->hwaddr));
    list_add_prev(&AcHead.node, &entry->node);
}

int tcpip_demo_init(void)
{
    uint32_t subnet;

    if (g_tcpip_snapshot.initialized != 0U) {
        return 0;
    }

    eth_init();
    arp_init();
    ip_init();
    tcp_init();
    socket_init();

    g_ifp = new_ifnet_class();
    if (g_ifp == NULL) {
        return -1;
    }

    if (g_ifp->init((char *)kTcpIpLocalIp, (char *)kTcpIpLocalMac, kTcpIpMtu) != 0) {
        return -2;
    }

    ifnet_register(g_ifp);
    subnet = tcpip_parse_ipv4("192.168.50.0");
    route_add(subnet, tcpip_parse_ipv4("255.255.255.0"), 0U, g_ifp);
    route_add(0U, 0U, 0U, g_ifp);
    tcpip_seed_self_arp();

    memset(&g_tcpip_snapshot, 0, sizeof(g_tcpip_snapshot));
    g_tcpip_snapshot.initialized = 1U;
    g_tcpip_snapshot.server_ready = 1U;
    printf("TcpIp stack initialized: ip=%s mac=%s\r\n", kTcpIpLocalIp, kTcpIpLocalMac);
    return 0;
}

int tcpip_demo_self_test(uint32_t iterations, uint32_t payload_len)
{
    uint32_t index;
    struct buf *tx;
    struct buf *rx;
    uint32_t i;

    if (g_tcpip_snapshot.initialized == 0U) {
        return -1;
    }

    if (iterations == 0U) {
        iterations = 1U;
    }

    if (payload_len == 0U) {
        payload_len = 32U;
    }

    for (index = 0; index < iterations; index++) {
        tx = buf_get((uint16_t)payload_len);
        if (tx == NULL) {
            g_tcpip_snapshot.fail_count++;
            g_tcpip_snapshot.last_error = 21U;
            return -2;
        }

        for (i = 0; i < payload_len; i++) {
            tx->data[i] = (uint8_t)((index + i) & 0xFFU);
        }

        tx->data_len = (uint16_t)payload_len;
        tx->data_mes_len = (uint16_t)payload_len;
        if (g_ifp->output(tx) != 0) {
            buf_free(tx);
            g_tcpip_snapshot.fail_count++;
            g_tcpip_snapshot.last_error = 22U;
            return -3;
        }
        buf_free(tx);

        rx = g_ifp->input();
        if (rx == NULL) {
            g_tcpip_snapshot.fail_count++;
            g_tcpip_snapshot.last_error = 23U;
            return -4;
        }

        if (rx->data_len != payload_len) {
            buf_free(rx);
            g_tcpip_snapshot.fail_count++;
            g_tcpip_snapshot.last_error = 24U;
            return -5;
        }

        for (i = 0; i < payload_len; i++) {
            if (rx->data[i] != (uint8_t)((index + i) & 0xFFU)) {
                buf_free(rx);
                g_tcpip_snapshot.fail_count++;
                g_tcpip_snapshot.last_error = 25U;
                return -6;
            }
        }
        buf_free(rx);

        g_tcpip_snapshot.loop_count++;
        g_tcpip_snapshot.last_payload_len = payload_len;
        g_tcpip_snapshot.pass_count++;
    }

    printf("TcpIp loopback self-test pass: loops=%lu payload=%lu\r\n",
           (unsigned long)iterations,
           (unsigned long)payload_len);
    return 0;
}

void tcpip_demo_get_snapshot(struct tcpip_demo_snapshot *out)
{
    if (out == NULL) {
        return;
    }

    *out = g_tcpip_snapshot;
}
