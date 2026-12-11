/*
 * suru_runtime.c - Minimal SURU runtime (Milestone 7).
 *
 * Linked into every compiled SURU program. Provides the `show` output
 * primitives used by generated code. Kept deliberately tiny and separate
 * from the compiler.
 */
#include <stdio.h>
#include <stdlib.h>

__attribute__((visibility("default")))
void suru_show_int(long long value) {
    printf("%lld\n", value);
}

__attribute__((visibility("default")))
void suru_show_text(const char *value) {
    if (!value) {
        fputs("(null)\n", stdout);
        return;
    }
    fputs(value, stdout);
    putchar('\n');
}

__attribute__((visibility("default")))
void suru_show_bool(int value) {
    fputs(value ? "true\n" : "false\n", stdout);
}