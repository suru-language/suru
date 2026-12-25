/*
 * runtime_platform.c - SURU runtime platform primitives (0.13).
 *
 * Allocation bookkeeping (live count + simulated failure), diagnostic
 * termination, and runtime init/shutdown. Extracted from suru_runtime.c so
 * the object model and the executable platform layer are separate units.
 */
#include "suru_runtime.h"
#include "runtime_platform.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

static long long live_allocations = 0;
static long long alloc_counter = 0;
static long long alloc_fail_after = -1;
static int runtime_initialized = 0;

void suru_test_alloc_fail_after(long long n) {
    alloc_fail_after = n;
    alloc_counter = 0;
}

void runtime_error(const char *file, long long line,
                   const char *fmt, ...) {
    va_list args;
    fflush(stdout);
    if (file && file[0]) fprintf(stderr, "%s:%lld: runtime error: ", file, line);
    else fputs("suru runtime error: ", stderr);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    exit(1);
}

void *checked_alloc(size_t count, size_t size) {
    if (alloc_fail_after >= 0 && alloc_counter >= alloc_fail_after) {
        runtime_error(NULL, 0, "simulated allocation failure");
    }
    alloc_counter++;
    if (size != 0 && count > SIZE_MAX / size) {
        runtime_error(NULL, 0, "allocation size overflow");
    }
    size_t total = count * size;
    if (total == 0) total = 1;
    void *p = malloc(total);
    if (!p) runtime_error(NULL, 0, "out of memory");
    live_allocations++;
    return p;
}

void checked_free(void *p) {
    if (!p) return;
    live_allocations--;
    free(p);
}

void suru_runtime_init(void) {
    runtime_initialized = 1;
    const char *af = getenv("SURU_TEST_ALLOC_FAIL_AFTER");
    if (af && af[0]) suru_test_alloc_fail_after(atoll(af));
}

void suru_runtime_shutdown(void) {
    if (!runtime_initialized) return;
    if (live_allocations != 0) {
        fprintf(stderr, "suru runtime: %lld allocation(s) still live at shutdown\n",
                live_allocations);
        if (getenv("SURU_RUNTIME_LEAK_CHECK")) { fflush(stderr); exit(1); }
    }
    runtime_initialized = 0;
}

long long suru_runtime_live_allocations(void) { return live_allocations; }
