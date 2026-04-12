#include "ringbuffer.h"

#include <stdlib.h>
#include <string.h>

static inline enum rt_ringbuffer_state rt_ringbuffer_status(struct rt_ringbuffer *rb)
{
    if (rb == NULL) {
        return RT_RINGBUFFER_EMPTY;
    }

    if (rb->read_index == rb->write_index) {
        if (rb->read_mirror == rb->write_mirror) {
            return RT_RINGBUFFER_EMPTY;
        } else {
            return RT_RINGBUFFER_FULL;
        }
    }

    return RT_RINGBUFFER_HALFFULL;
}

void rt_ringbuffer_init(struct rt_ringbuffer *rb, uint8_t *pool, int32_t size)
{
    if ((rb == NULL) || (pool == NULL) || (size <= 0)) {
        return;
    }

    rb->read_mirror = rb->read_index = 0;
    rb->write_mirror = rb->write_index = 0;
    rb->buffer_ptr = pool;
    rb->buffer_size = RT_ALIGN_DOWN((uint32_t)size, RT_ALIGN_SIZE);
}

size_t rt_ringbuffer_put(struct rt_ringbuffer *rb, const uint8_t *ptr, uint32_t length)
{
    uint32_t size;

    if ((rb == NULL) || (ptr == NULL) || (length == 0U)) {
        return 0;
    }

    size = rt_ringbuffer_space_len(rb);
    if (size == 0) {
        return 0;
    }

    if (size < length) {
        length = size;
    }

    if (rb->buffer_size - rb->write_index > length) {
        memcpy(&rb->buffer_ptr[rb->write_index], ptr, length);
        rb->write_index += length;
        return length;
    }

    memcpy(&rb->buffer_ptr[rb->write_index], &ptr[0], rb->buffer_size - rb->write_index);
    memcpy(&rb->buffer_ptr[0], &ptr[rb->buffer_size - rb->write_index],
           length - (rb->buffer_size - rb->write_index));

    rb->write_mirror = ~rb->write_mirror;
    rb->write_index = length - (rb->buffer_size - rb->write_index);
    return length;
}

size_t rt_ringbuffer_put_force(struct rt_ringbuffer *rb, const uint8_t *ptr, uint32_t length)
{
    uint32_t space_length;

    if ((rb == NULL) || (ptr == NULL) || (length == 0U)) {
        return 0;
    }

    space_length = rt_ringbuffer_space_len(rb);

    if (length > rb->buffer_size) {
        ptr = &ptr[length - rb->buffer_size];
        length = rb->buffer_size;
    }

    if (rb->buffer_size - rb->write_index > length) {
        memcpy(&rb->buffer_ptr[rb->write_index], ptr, length);
        rb->write_index += length;

        if (length > space_length) {
            rb->read_index = rb->write_index;
        }

        return length;
    }

    memcpy(&rb->buffer_ptr[rb->write_index], &ptr[0], rb->buffer_size - rb->write_index);
    memcpy(&rb->buffer_ptr[0], &ptr[rb->buffer_size - rb->write_index],
           length - (rb->buffer_size - rb->write_index));

    rb->write_mirror = ~rb->write_mirror;
    rb->write_index = length - (rb->buffer_size - rb->write_index);

    if (length > space_length) {
        if (rb->write_index <= rb->read_index) {
            rb->read_mirror = ~rb->read_mirror;
        }
        rb->read_index = rb->write_index;
    }

    return length;
}

size_t rt_ringbuffer_get(struct rt_ringbuffer *rb, uint8_t *ptr, uint32_t length)
{
    size_t size;

    if ((rb == NULL) || (ptr == NULL) || (length == 0U)) {
        return 0;
    }

    size = rt_ringbuffer_data_len(rb);
    if (size == 0) {
        return 0;
    }

    if (size < length) {
        length = (uint32_t)size;
    }

    if (rb->buffer_size - rb->read_index > length) {
        memcpy(ptr, &rb->buffer_ptr[rb->read_index], length);
        rb->read_index += length;
        return length;
    }

    memcpy(&ptr[0], &rb->buffer_ptr[rb->read_index], rb->buffer_size - rb->read_index);
    memcpy(&ptr[rb->buffer_size - rb->read_index], &rb->buffer_ptr[0],
           length - (rb->buffer_size - rb->read_index));

    rb->read_mirror = ~rb->read_mirror;
    rb->read_index = length - (rb->buffer_size - rb->read_index);
    return length;
}

size_t rt_ringbuffer_peek(struct rt_ringbuffer *rb, uint8_t **ptr)
{
    size_t size;

    if ((rb == NULL) || (ptr == NULL)) {
        return 0;
    }

    *ptr = NULL;
    size = rt_ringbuffer_data_len(rb);
    if (size == 0) {
        return 0;
    }

    *ptr = &rb->buffer_ptr[rb->read_index];

    if ((size_t)(rb->buffer_size - rb->read_index) > size) {
        rb->read_index += size;
        return size;
    }

    size = rb->buffer_size - rb->read_index;
    rb->read_mirror = ~rb->read_mirror;
    rb->read_index = 0;
    return size;
}

size_t rt_ringbuffer_putchar(struct rt_ringbuffer *rb, const uint8_t ch)
{
    if (rb == NULL) {
        return 0;
    }

    if (!rt_ringbuffer_space_len(rb)) {
        return 0;
    }

    rb->buffer_ptr[rb->write_index] = ch;

    if (rb->write_index == rb->buffer_size - 1) {
        rb->write_mirror = ~rb->write_mirror;
        rb->write_index = 0;
    } else {
        rb->write_index++;
    }

    return 1;
}

size_t rt_ringbuffer_putchar_force(struct rt_ringbuffer *rb, const uint8_t ch)
{
    enum rt_ringbuffer_state old_state;

    if (rb == NULL) {
        return 0;
    }

    old_state = rt_ringbuffer_status(rb);
    rb->buffer_ptr[rb->write_index] = ch;

    if (rb->write_index == rb->buffer_size - 1) {
        rb->write_mirror = ~rb->write_mirror;
        rb->write_index = 0;
        if (old_state == RT_RINGBUFFER_FULL) {
            rb->read_mirror = ~rb->read_mirror;
            rb->read_index = rb->write_index;
        }
    } else {
        rb->write_index++;
        if (old_state == RT_RINGBUFFER_FULL) {
            rb->read_index = rb->write_index;
        }
    }

    return 1;
}

size_t rt_ringbuffer_getchar(struct rt_ringbuffer *rb, uint8_t *ch)
{
    if ((rb == NULL) || (ch == NULL)) {
        return 0;
    }

    if (!rt_ringbuffer_data_len(rb)) {
        return 0;
    }

    *ch = rb->buffer_ptr[rb->read_index];

    if (rb->read_index == rb->buffer_size - 1) {
        rb->read_mirror = ~rb->read_mirror;
        rb->read_index = 0;
    } else {
        rb->read_index++;
    }

    return 1;
}

size_t rt_ringbuffer_data_len(struct rt_ringbuffer *rb)
{
    switch (rt_ringbuffer_status(rb)) {
    case RT_RINGBUFFER_EMPTY:
        return 0;
    case RT_RINGBUFFER_FULL:
        return rb->buffer_size;
    case RT_RINGBUFFER_HALFFULL:
    default: {
        size_t wi = rb->write_index;
        size_t ri = rb->read_index;

        if (wi > ri) {
            return wi - ri;
        }
        return rb->buffer_size - (ri - wi);
    }
    }
}

void rt_ringbuffer_reset(struct rt_ringbuffer *rb)
{
    if (rb == NULL) {
        return;
    }

    rb->read_mirror = 0;
    rb->read_index = 0;
    rb->write_mirror = 0;
    rb->write_index = 0;
}

struct rt_ringbuffer *rt_ringbuffer_create(uint32_t size)
{
    struct rt_ringbuffer *rb;
    uint8_t *pool;

    if (size == 0U) {
        return NULL;
    }

    size = RT_ALIGN_DOWN(size, RT_ALIGN_SIZE);

    rb = (struct rt_ringbuffer *)malloc(sizeof(struct rt_ringbuffer));
    if (rb == NULL) {
        return NULL;
    }

    pool = (uint8_t *)malloc(size);
    if (pool == NULL) {
        free(rb);
        return NULL;
    }

    rt_ringbuffer_init(rb, pool, (int32_t)size);
    return rb;
}

void rt_ringbuffer_destroy(struct rt_ringbuffer *rb)
{
    if (rb == NULL) {
        return;
    }

    free(rb->buffer_ptr);
    free(rb);
}
