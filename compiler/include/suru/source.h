#ifndef SURU_SOURCE_H
#define SURU_SOURCE_H

#include <stdint.h>

/*
 * Source coordinates are 1-based. Columns count UTF-8 bytes, not Unicode
 * scalar values or UTF-16 code units. Ranges are end-exclusive.
 */
typedef struct {
    uint32_t line;
    uint32_t column;
} SourcePosition;

typedef struct {
    uint32_t source_id; /* 0 means that source identity is not assigned. */
    SourcePosition start;
    SourcePosition end;
    int known;          /* false means no trustworthy range is available. */
} SourceSpan;

#endif /* SURU_SOURCE_H */
