#ifndef RINGBUFFER_H__
#define RINGBUFFER_H__

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RT_ALIGN_DOWN(size, align) ((size) & ~((align) - 1))
#define RT_ALIGN_SIZE 8

struct rt_ringbuffer
{
    uint8_t *buffer_ptr;
    uint32_t read_mirror : 1;
    uint32_t read_index : 31;
    uint32_t write_mirror : 1;
    uint32_t write_index : 31;
    uint32_t buffer_size;
};

enum rt_ringbuffer_state
{
    RT_RINGBUFFER_EMPTY,
    RT_RINGBUFFER_FULL,
    RT_RINGBUFFER_HALFFULL,
};

void rt_ringbuffer_init(struct rt_ringbuffer *rb, uint8_t *pool, int32_t size);
void rt_ringbuffer_reset(struct rt_ringbuffer *rb);
size_t rt_ringbuffer_put(struct rt_ringbuffer *rb, const uint8_t *ptr, uint32_t length);
size_t rt_ringbuffer_put_force(struct rt_ringbuffer *rb, const uint8_t *ptr, uint32_t length);
size_t rt_ringbuffer_putchar(struct rt_ringbuffer *rb, const uint8_t ch);
size_t rt_ringbuffer_putchar_force(struct rt_ringbuffer *rb, const uint8_t ch);
size_t rt_ringbuffer_get(struct rt_ringbuffer *rb, uint8_t *ptr, uint32_t length);
size_t rt_ringbuffer_peek(struct rt_ringbuffer *rb, uint8_t **ptr);
size_t rt_ringbuffer_getchar(struct rt_ringbuffer *rb, uint8_t *ch);
size_t rt_ringbuffer_data_len(struct rt_ringbuffer *rb);
struct rt_ringbuffer *rt_ringbuffer_create(uint32_t length);
void rt_ringbuffer_destroy(struct rt_ringbuffer *rb);

static inline uint32_t rt_ringbuffer_get_size(struct rt_ringbuffer *rb)
{
    return (rb != NULL) ? rb->buffer_size : 0U;
}

#define rt_ringbuffer_space_len(rb) ((rb)->buffer_size - rt_ringbuffer_data_len(rb))

#ifdef __cplusplus
}
#endif

#endif
