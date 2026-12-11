#ifndef SURU_SEMANTIC_H
#define SURU_SEMANTIC_H

#include "suru/ast.h"

/*
 * Semantic analysis (Milestone 4).
 *
 * Validates the AST: symbol tables with block scoping, declaration and
 * assignment rules, immutability enforcement, undefined identifiers,
 * function declaration/duplicate/call validation, expression typing, and
 * the entry-point rule (exactly one `main`).
 */

typedef enum {
    TYPE_NONE,
    TYPE_INT,
    TYPE_TEXT,
    TYPE_BOOL,
    TYPE_ERROR
} SuruType;

/*
 * Analyze a parsed program. Returns 1 if the program is valid, 0 if any
 * error was found.
 *
 * On error, up to `max_count` messages are written into `errors`
 * (format: "file:line:col: message" with file = "" meaning use the
 * program name supplied at creation), and the return value is 0.
 * Pass errors=NULL to only count/check.
 */
typedef struct SemAnalyzer SemAnalyzer;

SemAnalyzer *sem_new(const char *file_name);
void sem_free(SemAnalyzer *sa);

/* Analyze a whole program; returns 1 valid, 0 invalid. */
int sem_analyze(SemAnalyzer *sa, const AstNode *program);

/* Diagnostics access after sem_analyze. */
int sem_error_count(const SemAnalyzer *sa);
const char *sem_error(const SemAnalyzer *sa, int index); /* "file:L:C: msg" */
int sem_ok(const SemAnalyzer *sa);

const char *suru_type_to_string(SuruType type);

#endif /* SURU_SEMANTIC_H */
