/* SPDX-License-Identifier: MIT */
#include "platform.h"

#include <stddef.h>
static void fail(void)
{
    h743_write("H743_ALLOCATION_FAILURE\n");
    h743_finish(90);
    for (;;)
    {
    }
}
void* __wrap_malloc(size_t n)
{
    (void)n;
    fail();
    return NULL;
}
void* __wrap_calloc(size_t a, size_t b)
{
    (void)a;
    (void)b;
    fail();
    return NULL;
}
void* __wrap_realloc(void* p, size_t n)
{
    (void)p;
    (void)n;
    fail();
    return NULL;
}
void __wrap_free(void* p)
{
    (void)p;
    fail();
}
void* __wrap_aligned_alloc(size_t a, size_t b)
{
    (void)a;
    (void)b;
    fail();
    return NULL;
}
int __wrap_posix_memalign(void** p, size_t a, size_t b)
{
    (void)p;
    (void)a;
    (void)b;
    fail();
    return 1;
}
