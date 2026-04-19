#ifndef CSC_BPF_DEMO_H
#define CSC_BPF_DEMO_H

#include <stdint.h>

struct csc_demo_snapshot {
    uint8_t initialized;
    uint32_t loop_count;
    uint32_t pass_count;
    uint32_t fail_count;
    uint32_t ccnet_packets;
    uint32_t scp_tx_packets;
    uint32_t scp_rx_packets;
    uint32_t rpc_calls;
    uint32_t last_error;
    uint32_t last_payload_len;
};

struct ccbpf_demo_snapshot {
    uint8_t initialized;
    uint8_t attached;
    uint32_t pass_count;
    uint32_t fail_count;
    uint32_t last_error;
    uint32_t last_result;
    uint32_t last_image_len;
};

int csc_demo_init(void);
int csc_demo_self_test(uint32_t iterations, uint32_t payload_len);
void csc_demo_get_snapshot(struct csc_demo_snapshot *out);

int ccbpf_demo_self_test(void);
void ccbpf_demo_get_snapshot(struct ccbpf_demo_snapshot *out);

#endif
