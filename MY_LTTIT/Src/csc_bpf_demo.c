#include "csc_bpf_demo.h"

#include "bpf_builder.h"
#include "ccbpf.h"
#include "ccnet.h"
#include "common.h"
#include "heap.h"
#include "ir.h"
#include "ir_lowering.h"
#include "lexer.h"
#include "parser.h"
#include "rpc.h"
#include "rpc_tlv.h"
#include "scp.h"

#include <stdio.h>
#include <string.h>

#define CSC_NODE_ID_LOCAL 1U
#define CSC_NODE_ID_PEER 2U
#define CSC_NODE_COUNT 3
#define CSC_SCP_FD 1

struct demo_add_param {
    uint32_t a;
    uint32_t b;
};

struct demo_add_result {
    uint32_t sum;
};

static struct csc_demo_snapshot g_csc_snapshot;
static struct ccbpf_demo_snapshot g_ccbpf_snapshot;
static struct rpc_transport_class *g_rpc_transport;
static uint8_t g_ccnet_raw[CCNET_MAX_PACKET];
static size_t g_ccnet_raw_len;

void exit(int status)
{
    printf("fatal: exit(%d)\r\n", status);
    while (1) {
    }
}

void abort(void)
{
    printf("fatal: abort\r\n");
    while (1) {
    }
}

static int csc_capture_link(void *ctx, void *data, size_t len)
{
    (void)ctx;

    if (len > sizeof(g_ccnet_raw)) {
        len = sizeof(g_ccnet_raw);
    }

    memcpy(g_ccnet_raw, data, len);
    g_ccnet_raw_len = len;
    g_csc_snapshot.ccnet_packets++;
    return 0;
}

static int csc_scp_loop_send(void *user, const void *buf, size_t len)
{
    int rc;

    (void)user;

    g_csc_snapshot.scp_tx_packets++;
    rc = scp_input(NULL, (void *)buf, len);
    if (rc == 0) {
        g_csc_snapshot.scp_rx_packets++;
        return (int)len;
    }

    return rc;
}

static int csc_scp_loop_recv(void *user, void *buf, size_t maxlen)
{
    (void)user;
    (void)buf;
    (void)maxlen;
    return 0;
}

static int csc_scp_loop_close(void *user)
{
    (void)user;
    return 0;
}

static size_t csc_rpc_loop_send(void *user, const uint8_t *buf, size_t len)
{
    struct rpc_transport_class *transport;

    transport = (struct rpc_transport_class *)user;
    g_csc_snapshot.rpc_calls++;
    rpc_on_data(transport, buf, len);
    return len;
}

static size_t csc_rpc_loop_recv(void *user, uint8_t *buf, size_t maxlen)
{
    (void)user;
    (void)buf;
    (void)maxlen;
    return 0U;
}

static void csc_rpc_loop_close(void *user)
{
    (void)user;
}

static int demo_add_parse(const uint8_t *tlv, size_t len, void *param_out)
{
    struct demo_add_param *out;
    size_t used;

    out = (struct demo_add_param *)param_out;
    memset(out, 0, sizeof(*out));

    used = tlv_read_u32(tlv, len, &out->a);
    if ((used == 0U) || (used >= len)) {
        return -1;
    }

    if (tlv_read_u32(tlv + used, len - used, &out->b) == 0U) {
        return -1;
    }

    return 0;
}

static int demo_add_handler(const void *param, void *result)
{
    const struct demo_add_param *in;
    struct demo_add_result *out;

    in = (const struct demo_add_param *)param;
    out = (struct demo_add_result *)result;
    out->sum = in->a + in->b;
    return 0;
}

static int demo_add_encode(void *result_struct, uint8_t *out_buf, size_t *out_len)
{
    struct demo_add_result *result;
    size_t len;

    if ((result_struct == NULL) || (out_buf == NULL) || (out_len == NULL) || (*out_len < 7U)) {
        return -1;
    }

    result = (struct demo_add_result *)result_struct;
    len = tlv_write_u32(out_buf, result->sum);
    *out_len = len;
    return 0;
}

int csc_demo_init(void)
{
    static struct scp_transport_class scp_transport;
    static uint8_t initialized;

    if (initialized != 0U) {
        return 0;
    }

    memset(&g_csc_snapshot, 0, sizeof(g_csc_snapshot));
    g_ccnet_raw_len = 0U;

    if (ccnet_init(CSC_NODE_ID_LOCAL, CSC_NODE_COUNT) != 0) {
        return -1;
    }
    ccnet_register_node_link(CSC_NODE_ID_PEER, csc_capture_link);
    ccnet_graph_set_edge(CSC_NODE_ID_LOCAL, CSC_NODE_ID_PEER, 1);
    ccnet_graph_set_edge(CSC_NODE_ID_PEER, CSC_NODE_ID_LOCAL, 1);
    ccnet_build_routing_table();

    scp_init(4U);
    scp_transport.send = csc_scp_loop_send;
    scp_transport.recv = csc_scp_loop_recv;
    scp_transport.close = csc_scp_loop_close;
    scp_transport.user = NULL;
    if (scp_stream_alloc(&scp_transport, CSC_SCP_FD, CSC_SCP_FD) == NULL) {
        return -2;
    }

    rpc_init(4U, 4U, 4U);
    g_rpc_transport = rpc_trans_class_create((void *)csc_rpc_loop_send,
                                             (void *)csc_rpc_loop_recv,
                                             (void *)csc_rpc_loop_close,
                                             NULL);
    if (g_rpc_transport == NULL) {
        return -3;
    }
    g_rpc_transport->user = g_rpc_transport;
    rpc_register_method("demo.add",
                        demo_add_parse,
                        demo_add_handler,
                        demo_add_encode,
                        NULL,
                        NULL);
    rpc_bind_transport("demo.add", g_rpc_transport);

    initialized = 1U;
    g_csc_snapshot.initialized = 1U;
    printf("CSC initialized: ccnet/scp/rpc loopback ready\r\n");
    return 0;
}

int csc_demo_self_test(uint32_t iterations, uint32_t payload_len)
{
    uint8_t payload[96];
    uint8_t rx_buf[96];
    uint8_t tlv[16];
    uint8_t resp[16];
    struct ccnet_send_parameter send_param;
    struct ccnet_hdr *hdr;
    uint32_t index;
    uint32_t i;
    uint32_t sum;
    size_t tlv_len;
    size_t resp_len;
    int rc;

    rc = csc_demo_init();
    if (rc != 0) {
        return rc;
    }

    if (iterations == 0U) {
        iterations = 1U;
    }
    if (payload_len == 0U) {
        payload_len = 16U;
    }
    if (payload_len > sizeof(payload)) {
        payload_len = sizeof(payload);
    }

    send_param.dst = CSC_NODE_ID_PEER;
    send_param.ttl = CCNET_TTL_DEFAULT;
    send_param.type = CCNET_TYPE_DATA;

    for (index = 0U; index < iterations; index++) {
        for (i = 0U; i < payload_len; i++) {
            payload[i] = (uint8_t)((index + i) & 0xFFU);
        }

        g_ccnet_raw_len = 0U;
        rc = ccnet_output(&send_param, payload, (int)payload_len);
        if ((rc != 0) || (g_ccnet_raw_len != (sizeof(struct ccnet_hdr) + payload_len))) {
            g_csc_snapshot.fail_count++;
            g_csc_snapshot.last_error = 11U;
            return -11;
        }

        hdr = (struct ccnet_hdr *)g_ccnet_raw;
        if ((ntohs(hdr->src) != CSC_NODE_ID_LOCAL) ||
            (ntohs(hdr->dst) != CSC_NODE_ID_PEER) ||
            (ntohs(hdr->len) != payload_len) ||
            (in_checksum(g_ccnet_raw, g_ccnet_raw_len) != 0U)) {
            g_csc_snapshot.fail_count++;
            g_csc_snapshot.last_error = 12U;
            return -12;
        }

        memset(rx_buf, 0, sizeof(rx_buf));
        rc = scp_send(CSC_SCP_FD, payload, payload_len);
        if (rc != 0) {
            g_csc_snapshot.fail_count++;
            g_csc_snapshot.last_error = 21U;
            return -21;
        }

        rc = scp_recv(CSC_SCP_FD, rx_buf, payload_len);
        if (rc != (int)payload_len) {
            g_csc_snapshot.fail_count++;
            g_csc_snapshot.last_error = 22U;
            return -22;
        }

        if (memcmp(payload, rx_buf, payload_len) != 0) {
            g_csc_snapshot.fail_count++;
            g_csc_snapshot.last_error = 23U;
            return -23;
        }

        tlv_len = 0U;
        tlv_len += tlv_write_u32(tlv + tlv_len, index);
        tlv_len += tlv_write_u32(tlv + tlv_len, payload_len);
        resp_len = sizeof(resp);
        rc = rpc_call_with_tlv("demo.add", tlv, tlv_len, resp, &resp_len, 100U);
        if (rc != 0) {
            g_csc_snapshot.fail_count++;
            g_csc_snapshot.last_error = 31U;
            return -31;
        }

        if ((tlv_read_u32(resp, resp_len, &sum) == 0U) || (sum != (index + payload_len))) {
            g_csc_snapshot.fail_count++;
            g_csc_snapshot.last_error = 32U;
            return -32;
        }

        g_csc_snapshot.loop_count++;
        g_csc_snapshot.pass_count++;
        g_csc_snapshot.last_payload_len = payload_len;
    }

    printf("CSC self-test pass: loops=%lu payload=%lu\r\n",
           (unsigned long)iterations,
           (unsigned long)payload_len);
    return 0;
}

void csc_demo_get_snapshot(struct csc_demo_snapshot *out)
{
    if (out == NULL) {
        return;
    }

    *out = g_csc_snapshot;
}

int ccbpf_demo_self_test(void)
{
    static const char kHookSource[] =
        "struct udp_hdr {\n"
        "    unsigned short sport;\n"
        "    unsigned short dport;\n"
        "};\n"
        "\n"
        "int hook(void *ctx)\n"
        "{\n"
        "    unsigned int x;\n"
        "    unsigned int y;\n"
        "    struct udp_hdr *uh;\n"
        "\n"
        "    uh = (struct udp_hdr *)&ctx[0];\n"
        "    x = ntohs(uh->sport);\n"
        "    y = ntohs(uh->dport);\n"
        "    return x + y;\n"
        "}\n";
    struct {
        uint16_t sport;
        uint16_t dport;
    } frame;
    struct lexer lex;
    struct Parser *parser;
    struct bpf_builder builder;
    struct ir_mes ir_message;
    struct ccbpf_program *program;
    struct bpf_insn *insns;
    uint8_t *image;
    size_t image_len;
    int insn_count;
    uint32_t result;

    memset(&g_ccbpf_snapshot, 0, sizeof(g_ccbpf_snapshot));

    ir_init();
    compiler_init(16U, 4096U, 2048U);
    lexer_set_input_buffer(kHookSource, strlen(kHookSource));
    lexer_init(&lex);
    parser = parser_new(&lex);
    parser_program(parser);
    frontend_destroy(&lex);

    bpf_builder_init(&builder, 3072U);
    ir_mes_get(&ir_message);
    ir_lower_program(ir_message.ir_head, ir_message.label_count, &builder);

    insns = bpf_builder_data(&builder);
    insn_count = bpf_builder_count(&builder);
    image_len = 0U;
    image = ccbpf_pack_memory(insns, (size_t)insn_count, &image_len);
    if ((image == NULL) || (image_len == 0U)) {
        g_ccbpf_snapshot.fail_count++;
        g_ccbpf_snapshot.last_error = 41U;
        bpf_builder_free(&builder);
        return -41;
    }

    frame.sport = htons(10000U);
    frame.dport = htons(20000U);
    program = ccbpf_load_from_memory(image, image_len);
    if (program == NULL) {
        g_ccbpf_snapshot.fail_count++;
        g_ccbpf_snapshot.last_error = 42U;
        bpf_builder_free(&builder);
        return -42;
    }

    result = ccbpf_run_frame(program, &frame, sizeof(frame));
    if (result != 30000U) {
        ccbpf_unload(program);
        g_ccbpf_snapshot.fail_count++;
        g_ccbpf_snapshot.last_error = 43U;
        bpf_builder_free(&builder);
        return -43;
    }

    ccbpf_unload(program);

    hook_detach("hook_udp_input");
    if (hook_attach("hook_udp_input", image, image_len) != 0) {
        g_ccbpf_snapshot.fail_count++;
        g_ccbpf_snapshot.last_error = 44U;
        bpf_builder_free(&builder);
        return -44;
    }

    result = hook_run("hook_udp_input", (uint8_t *)&frame, sizeof(frame));
    if (result != 30000U) {
        hook_detach("hook_udp_input");
        g_ccbpf_snapshot.fail_count++;
        g_ccbpf_snapshot.last_error = 45U;
        bpf_builder_free(&builder);
        return -45;
    }

    hook_detach("hook_udp_input");
    bpf_builder_free(&builder);

    g_ccbpf_snapshot.initialized = 1U;
    g_ccbpf_snapshot.attached = 1U;
    g_ccbpf_snapshot.pass_count++;
    g_ccbpf_snapshot.last_result = result;
    g_ccbpf_snapshot.last_image_len = (uint32_t)image_len;

    printf("ccBPF self-test pass: image=%lu result=%lu\r\n",
           (unsigned long)image_len,
           (unsigned long)result);
    return 0;
}

void ccbpf_demo_get_snapshot(struct ccbpf_demo_snapshot *out)
{
    if (out == NULL) {
        return;
    }

    *out = g_ccbpf_snapshot;
}
