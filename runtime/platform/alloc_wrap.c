/* Link-time allocation interception wrappers for strict bounded tests.
 * This archive member is pulled only when linking with
 * -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free; without
 * wrapping it is dead and adds no undefined heap references to the binary. */
#include "bounded_runtime.h"
#include <stddef.h>

void *__real_malloc(size_t size);
void *__real_calloc(size_t n, size_t size);
void *__real_realloc(void *ptr, size_t size);
void __real_free(void *ptr);

void *__wrap_malloc(size_t size) {
    suru_bounded_alloc_note();
    return __real_malloc(size);
}

void *__wrap_calloc(size_t n, size_t size) {
    suru_bounded_alloc_note();
    return __real_calloc(n, size);
}

void *__wrap_realloc(void *ptr, size_t size) {
    suru_bounded_alloc_note();
    return __real_realloc(ptr, size);
}

void __wrap_free(void *ptr) {
    suru_bounded_alloc_note();
    __real_free(ptr);
}
