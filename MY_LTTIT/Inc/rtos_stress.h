#ifndef RTOS_STRESS_H
#define RTOS_STRESS_H

#include <stdint.h>

#define RTOS_STRESS_WORKERS 4

struct rtos_stress_snapshot {
    uint8_t initialized;
    uint8_t enabled;
    uint8_t worker_count;
    uint8_t reserved;
    uint32_t start_count;
    uint32_t stop_count;
    uint32_t supervisor_rounds;
    uint32_t error_count;
    uint32_t total_iterations;
    uint32_t worker_iterations[RTOS_STRESS_WORKERS];
    uint32_t worker_checksums[RTOS_STRESS_WORKERS];
    uint32_t worker_last_tick[RTOS_STRESS_WORKERS];
};

int rtos_stress_init(void);
void rtos_stress_start(void);
void rtos_stress_stop(void);
void rtos_stress_reset(void);
void rtos_stress_get_snapshot(struct rtos_stress_snapshot *out);

#endif
