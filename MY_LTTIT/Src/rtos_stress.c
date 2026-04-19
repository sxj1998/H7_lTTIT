#include "rtos_stress.h"

#include "schedule.h"

#include <stddef.h>
#include <string.h>

#define RTOS_STRESS_STALL_TICKS 200U

struct stress_worker_arg {
    uint32_t index;
};

static volatile uint8_t g_stress_initialized;
static volatile uint8_t g_stress_enabled;
static volatile uint32_t g_stress_start_count;
static volatile uint32_t g_stress_stop_count;
static volatile uint32_t g_stress_supervisor_rounds;
static volatile uint32_t g_stress_error_count;
static volatile uint32_t g_stress_total_iterations;
static volatile uint32_t g_stress_worker_iterations[RTOS_STRESS_WORKERS];
static volatile uint32_t g_stress_worker_checksums[RTOS_STRESS_WORKERS];
static volatile uint32_t g_stress_worker_last_tick[RTOS_STRESS_WORKERS];

static struct stress_worker_arg g_worker_args[RTOS_STRESS_WORKERS];
static TaskHandle_t g_worker_tasks[RTOS_STRESS_WORKERS];
static TaskHandle_t g_supervisor_task;

static void StressWorkerTask(void *arg)
{
    const struct stress_worker_arg *worker_arg;
    uint32_t index;
    uint32_t state;
    uint32_t i;

    worker_arg = (const struct stress_worker_arg *)arg;
    index = worker_arg->index;
    state = 0x13579BDFU + (index * 0x1020304U);

    for (;;) {
        if (g_stress_enabled == 0U) {
            task_delay(20U);
            continue;
        }

        for (i = 0; i < (800U + (index * 200U)); i++) {
            state = (state * 1664525U) + 1013904223U + index;
            state ^= (state >> ((index % 5U) + 3U));
            state += (i << (index & 3U));
        }

        g_stress_worker_checksums[index] = state;
        g_stress_worker_iterations[index]++;
        g_stress_total_iterations++;
        g_stress_worker_last_tick[index] = rtos_now_time();

        task_delay((uint16_t)(1U + (index % 3U)));
    }
}

static void StressSupervisorTask(void *arg)
{
    uint32_t i;
    uint32_t now;

    (void)arg;

    for (;;) {
        if (g_stress_enabled != 0U) {
            now = rtos_now_time();
            g_stress_supervisor_rounds++;

            for (i = 0; i < RTOS_STRESS_WORKERS; i++) {
                if ((g_stress_worker_last_tick[i] != 0U) &&
                    ((now - g_stress_worker_last_tick[i]) > RTOS_STRESS_STALL_TICKS)) {
                    g_stress_error_count++;
                }
            }
        }

        task_delay(100U);
    }
}

int rtos_stress_init(void)
{
    uint32_t i;

    if (g_stress_initialized != 0U) {
        return 0;
    }

    memset((void *)g_worker_tasks, 0, sizeof(g_worker_tasks));
    g_supervisor_task = NULL;
    g_stress_enabled = 0U;
    g_stress_start_count = 0U;
    g_stress_stop_count = 0U;
    g_stress_supervisor_rounds = 0U;
    g_stress_error_count = 0U;
    g_stress_total_iterations = 0U;
    memset((void *)g_stress_worker_iterations, 0, sizeof(g_stress_worker_iterations));
    memset((void *)g_stress_worker_checksums, 0, sizeof(g_stress_worker_checksums));
    memset((void *)g_stress_worker_last_tick, 0, sizeof(g_stress_worker_last_tick));

    for (i = 0; i < RTOS_STRESS_WORKERS; i++) {
        g_worker_args[i].index = i;
        if (task_create(StressWorkerTask,
                        160U,
                        &g_worker_args[i],
                        1U,
                        (uint8_t)(14U + i),
                        0U,
                        &g_worker_tasks[i]) == 0U) {
            return -1;
        }
    }

    if (task_create(StressSupervisorTask,
                    128U,
                    NULL,
                    5U,
                    18U,
                    0U,
                    &g_supervisor_task) == 0U) {
        return -1;
    }

    g_stress_initialized = 1U;
    return 0;
}

void rtos_stress_start(void)
{
    uint32_t i;
    uint32_t now;

    if (g_stress_initialized == 0U) {
        return;
    }

    now = rtos_now_time();
    g_stress_enabled = 1U;
    g_stress_start_count++;
    for (i = 0; i < RTOS_STRESS_WORKERS; i++) {
        g_stress_worker_last_tick[i] = now;
    }
}

void rtos_stress_stop(void)
{
    if (g_stress_initialized == 0U) {
        return;
    }

    g_stress_enabled = 0U;
    g_stress_stop_count++;
}

void rtos_stress_reset(void)
{
    g_stress_enabled = 0U;
    g_stress_start_count = 0U;
    g_stress_stop_count = 0U;
    g_stress_supervisor_rounds = 0U;
    g_stress_error_count = 0U;
    g_stress_total_iterations = 0U;
    memset((void *)g_stress_worker_iterations, 0, sizeof(g_stress_worker_iterations));
    memset((void *)g_stress_worker_checksums, 0, sizeof(g_stress_worker_checksums));
    memset((void *)g_stress_worker_last_tick, 0, sizeof(g_stress_worker_last_tick));
}

void rtos_stress_get_snapshot(struct rtos_stress_snapshot *out)
{
    uint32_t i;

    if (out == NULL) {
        return;
    }

    memset(out, 0, sizeof(*out));
    out->initialized = g_stress_initialized;
    out->enabled = g_stress_enabled;
    out->worker_count = RTOS_STRESS_WORKERS;
    out->start_count = g_stress_start_count;
    out->stop_count = g_stress_stop_count;
    out->supervisor_rounds = g_stress_supervisor_rounds;
    out->error_count = g_stress_error_count;
    out->total_iterations = g_stress_total_iterations;

    for (i = 0; i < RTOS_STRESS_WORKERS; i++) {
        out->worker_iterations[i] = g_stress_worker_iterations[i];
        out->worker_checksums[i] = g_stress_worker_checksums[i];
        out->worker_last_tick[i] = g_stress_worker_last_tick[i];
    }
}
