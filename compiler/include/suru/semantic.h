#ifndef SURU_SEMANTIC_H
#define SURU_SEMANTIC_H

#include "suru/ast.h"

/*
 * Semantic analysis (Milestones 4 / 0.2).
 *
 * SuruType is defined in ast.h so every phase shares one vocabulary.
 *
 * Validates the AST: signature table (hoisted, forward calls, recursion),
 * scoped symbol tables (globals + block scopes), declaration/assignment
 * rules, immutability (hold + parameters), undefined identifiers,
 * duplicate functions/params, expression typing, exact call arity/types,
 * give/return correctness, and return-path analysis.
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

/* Canonical semantic record: one "REF <kind> <name> <identity> <type>
 * <line> <col>" string per resolved identifier reference, in source order.
 * The caller owns the array and each string. */
char **sem_reference_records(const SemAnalyzer *sa, int *out_count);

#endif /* SURU_SEMANTIC_H */
