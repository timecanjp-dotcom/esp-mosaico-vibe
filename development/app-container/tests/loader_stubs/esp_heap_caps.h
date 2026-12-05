#pragma once
#include <stddef.h>
#include <stdlib.h>
#define MALLOC_CAP_8BIT 1
static inline void *heap_caps_aligned_alloc(size_t alignment, size_t size, unsigned caps)
{
    (void)alignment; (void)caps;
    return malloc(size);
}
