#ifndef ATOMIC_H
#define ATOMIC_H

#include <stdint.h>
#include "stm32h7xx.h"

static inline uint32_t atomic_irq_save(void)
{
    uint32_t primask;

    primask = __get_PRIMASK();
    __disable_irq();
    __DMB();
    return primask;
}

static inline void atomic_irq_restore(uint32_t primask)
{
    __DMB();
    if ((primask & 1U) == 0U) {
        __enable_irq();
    }
}

static inline uint32_t atomic_add_return(uint32_t i, uint32_t *v)
{
    uint32_t primask;
    uint32_t out;

    primask = atomic_irq_save();
    *v += i;
    out = *v;
    atomic_irq_restore(primask);
    return out;
}

static inline void atomic_add(uint32_t i, uint32_t *v)
{
    (void)atomic_add_return(i, v);
}

static inline uint32_t atomic_sub_return(uint32_t i, uint32_t *v)
{
    uint32_t primask;
    uint32_t out;

    primask = atomic_irq_save();
    *v -= i;
    out = *v;
    atomic_irq_restore(primask);
    return out;
}

static inline void atomic_sub(uint32_t i, uint32_t *v)
{
    (void)atomic_sub_return(i, v);
}

static inline uint32_t atomic_set_return(uint32_t i, uint32_t *v)
{
    uint32_t primask;
    uint32_t out;

    primask = atomic_irq_save();
    out = *v;
    *v = i;
    atomic_irq_restore(primask);
    return out;
}

static inline void atomic_set(uint32_t i, uint32_t *v)
{
    (void)atomic_set_return(i, v);
}

static inline uint32_t atomic_read(const uint32_t *v)
{
    return *v;
}

#define atomic_inc(v)        atomic_add(1U, (v))
#define atomic_dec(v)        atomic_sub(1U, (v))
#define atomic_inc_return(v) atomic_add_return(1U, (v))
#define atomic_dec_return(v) atomic_sub_return(1U, (v))

static inline uint32_t atomic_cmpxchg(uint32_t *v,
                                      uint32_t old,
                                      uint32_t newv)
{
    uint32_t primask;
    uint32_t cur;

    primask = atomic_irq_save();
    cur = *v;
    if (cur == old) {
        *v = newv;
    }
    atomic_irq_restore(primask);
    return cur;
}

extern volatile uint32_t preempt_count;

static inline void preempt_disable(void)
{
    atomic_inc((uint32_t *)&preempt_count);
}

static inline void preempt_enable(void)
{
    atomic_dec((uint32_t *)&preempt_count);
}

static inline uint32_t preempt_count_get(void)
{
    return atomic_read((const uint32_t *)&preempt_count);
}

typedef struct {
    uint32_t val;
    uint32_t owner_nesting;
} spinlock_t;

static inline void spinlock_init(spinlock_t *l)
{
    atomic_set(0U, &l->val);
    l->owner_nesting = 0U;
}

static inline void spin_lock(spinlock_t *l)
{
    preempt_disable();

    if (l->owner_nesting > 0U) {
        l->owner_nesting++;
        return;
    }

    while (atomic_cmpxchg(&l->val, 0U, 1U) != 0U) {
    }

    l->owner_nesting = 1U;
}

static inline void spin_unlock(spinlock_t *l)
{
    if (l->owner_nesting == 0U) {
        preempt_enable();
        return;
    }

    l->owner_nesting--;

    if (l->owner_nesting == 0U) {
        atomic_set(0U, &l->val);
    }

    preempt_enable();
}

#endif
