/* SURU 0.15 bounded-memory platform boundary: process/output and allocation
 * guard. Allocation-free: raw POSIX write/_exit only; no stdio. */
#include "bounded_runtime.h"
#include "bounded_text.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

static const char *bnd_err_text(int code) {
    switch (code) {
        case SURU_BND_ERR_CAPACITY_EXHAUSTED:
            return "bounded runtime: fixed-capacity collection exhausted\n";
        case SURU_BND_ERR_BOUNDS:
            return "bounded runtime: collection index out of range\n";
        case SURU_BND_ERR_INVALID_CAPACITY:
            return "bounded runtime: invalid capacity\n";
        case SURU_BND_ERR_CAPACITY_OVERFLOW:
            return "bounded runtime: capacity calculation overflow\n";
        case SURU_BND_ERR_INVALID_ACCESS:
            return "bounded runtime: invalid storage access\n";
        case SURU_BND_ERR_REGION_EXHAUSTED:
            return "bounded runtime: region exhausted\n";
        case SURU_BND_ERR_REGION_INVALID_ACCESS:
            return "bounded runtime: invalid region access\n";
        case SURU_BND_ERR_REGION_LIFETIME:
            return "bounded runtime: region lifetime violation\n";
        case SURU_BND_ERR_ALIGNMENT:
            return "bounded runtime: alignment error\n";
        case SURU_BND_ERR_STORAGE_ESCAPE:
            return "bounded runtime: storage escape violation\n";
        case SURU_BND_ERR_STACK_LIMIT:
            return "bounded runtime: stack resource limit exceeded\n";
        case SURU_BND_ERR_UNSUPPORTED:
            return "bounded runtime: unsupported bounded operation\n";
        case SURU_BND_ERR_INVALID_ELEMENT:
            return "bounded runtime: invalid collection element\n";
        case SURU_BND_ERR_TEXT_INDEX:
            return "bounded runtime: text index out of range\n";
        case SURU_BND_ERR_TEXT_BUFFER_EXHAUSTED:
            return "bounded runtime: text buffer exhausted\n";
        case SURU_BND_ERR_INVALID_UTF8:
            return "bounded runtime: invalid UTF-8 text\n";
        case SURU_BND_ERR_INVALID_TEXT:
            return "bounded runtime: invalid text value\n";
        case SURU_BND_ERR_TEXT_CAPACITY_OVERFLOW:
            return "bounded runtime: text capacity calculation overflow\n";
        case SURU_BND_ERR_MAP_DUPLICATE_KEY:
            return "bounded runtime: duplicate map key\n";
        case SURU_BND_ERR_MAP_MISSING_KEY:
            return "bounded runtime: map key missing\n";
        default:
            return "bounded runtime: error\n";
    }
}

static size_t bnd_strlen(const char *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

static void bnd_write_fd(int fd, const char *s, size_t n) {
    while (n > 0) {
        ssize_t w = write(fd, s, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return;
        }
        s += (size_t)w;
        n -= (size_t)w;
    }
}

void suru_bounded_fail(int error_code) {
    const char *msg = bnd_err_text(error_code);
    bnd_write_fd(2, msg, bnd_strlen(msg));
    _exit(1);
}

void suru_bounded_show_int(long long value) {
    char buf[32];
    size_t pos = sizeof(buf);
    int neg = value < 0;
    unsigned long long u = neg ? (unsigned long long)(-(value + 1)) + 1ULL
                               : (unsigned long long)value;
    if (u == 0) {
        buf[--pos] = '0';
    } else {
        while (u > 0) {
            buf[--pos] = (char)('0' + (u % 10ULL));
            u /= 10ULL;
        }
    }
    if (neg) buf[--pos] = '-';
    char line[40];
    size_t len = sizeof(buf) - pos;
    for (size_t i = 0; i < len; i++) line[i] = buf[pos + i];
    line[len] = '\n';
    bnd_write_fd(1, line, len + 1);
}

void suru_bounded_show_bool(int value) {
    if (value) bnd_write_fd(1, "true\n", 5);
    else bnd_write_fd(1, "false\n", 6);
}

void suru_bounded_show_text(const SuruBoundedText *t) {
    int st = suru_bounded_text_try_validate(t);
    if (st != SURU_BND_OK) suru_bounded_fail(st);
    if (t->byte_len > 0)
        bnd_write_fd(1, (const char *)t->bytes, (size_t)t->byte_len);
    bnd_write_fd(1, "\n", 1);
}

/* Allocation guard: begin/end counters plus wrappers used when linking with
 * -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free in strict
 * allocation tests. No heap allocation in this file. */
static volatile int bnd_guard_active = 0;
static volatile long long bnd_guard_count = 0;
static volatile long long bnd_guard_violations = 0;

void suru_bounded_alloc_guard_begin(void) {
    bnd_guard_active = 1;
    bnd_guard_count = 0;
    bnd_guard_violations = 0;
}

void suru_bounded_alloc_guard_end(void) {
    bnd_guard_active = 0;
}

long long suru_bounded_alloc_guard_count(void) {
    return bnd_guard_count;
}

static void bnd_note_alloc(void) {
    bnd_guard_count++;
    if (bnd_guard_active) {
        bnd_guard_violations++;
        bnd_write_fd(2, "bounded runtime: prohibited heap allocation\n",
                     bnd_strlen("bounded runtime: prohibited heap allocation\n"));
        _exit(99);
    }
}

void suru_bounded_alloc_note(void) {
    bnd_note_alloc();
}

void suru_bounded_runtime_init(int argc, char **argv) {
    (void)argc;
    (void)argv;
    suru_bounded_alloc_guard_begin();
}

void suru_bounded_runtime_shutdown(void) {
    suru_bounded_alloc_guard_end();
}
