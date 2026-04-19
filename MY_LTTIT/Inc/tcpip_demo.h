#ifndef TCPIP_DEMO_H
#define TCPIP_DEMO_H

#include <stdint.h>

struct tcpip_demo_snapshot {
    uint8_t initialized;
    uint8_t server_ready;
    uint32_t loop_count;
    uint32_t pass_count;
    uint32_t fail_count;
    uint32_t last_error;
    uint32_t last_payload_len;
};

int tcpip_demo_init(void);
int tcpip_demo_self_test(uint32_t iterations, uint32_t payload_len);
void tcpip_demo_get_snapshot(struct tcpip_demo_snapshot *out);

#endif
