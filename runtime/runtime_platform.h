/*
 * runtime_platform.h - SURU runtime platform primitives (0.12).
 *
 * Internal interface: allocation accounting with failure injection,
 * diagnostic termination, and process lifecycle. Public callers use
 * suru_runtime.h only.
 */
#ifndef SURU_RUNTIME_PLATFORM_H
#define SURU_RUNTIME_PLATFORM_H

#include <stddef.h>

void *checked_alloc(size_t count, size_t size);
void checked_free(void *p);
void runtime_error(const char *file, long long line, const char *fmt, ...);

#endif /* SURU_RUNTIME_PLATFORM_H */
