/*
 * c_semantic_dump.c - canonical semantic records from the C reference
 * analyzer, for differential testing against the SURU analyzer.
 *
 * Output per file:
 *   FILE <path>
 *   REF <kind> <name> <identity> <type> <line> <col>
 *   ...
 *   SEMERR <class>
 * or
 *   SEMERR <class>
 *
 * Error classes are derived from the first diagnostic's message so both
 * implementations can be compared without matching free-form wording.
 */
#include "suru/modules.h"
#include "suru/semantic.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *error_class(const char *msg) {
    if (!msg) return "semantic";
    if (strstr(msg, "undefined identifier")) return "undefined_identifier";
    if (strstr(msg, "undefined function")) return "undefined_function";
    if (strstr(msg, "already declared")) return "duplicate_declaration";
    if (strstr(msg, "duplicate function")) return "duplicate_function";
    if (strstr(msg, "duplicate parameter")) return "duplicate_parameter";
    if (strstr(msg, "cannot assign to immutable")) return "immutable_assignment";
    if (strstr(msg, "cannot assign to undeclared")) return "undeclared_assignment";
    if (strstr(msg, "type mismatch in assignment")) return "assignment_type";
    if (strstr(msg, "return type mismatch")) return "return_type";
    if (strstr(msg, "may finish without returning")) return "missing_return";
    if (strstr(msg, "must be Bool")) return "condition_type";
    if (strstr(msg, "requires Int operands")) return "operand_type";
    if (strstr(msg, "requires Bool operands")) return "operand_type";
    if (strstr(msg, "must all have the same type")) return "heterogeneous_literal";
    if (strstr(msg, "same type")) return "operand_type";
    if (strstr(msg, "expects")) return "call_arity";
    if (strstr(msg, "operand type is")) return "argument_type";
    if (strstr(msg, "has type")) return "argument_type";
    if (strstr(msg, "requires a Text")) return "argument_type";
    if (strstr(msg, "text index must be Int")) return "argument_type";
    if (strstr(msg, "accepts Int, Bool, or Text")) return "argument_type";
    if (strstr(msg, "requires Int, Bool, or Text")) return "argument_type";
    if (strstr(msg, "argument")) return "argument_type";
    if (strstr(msg, "requires a List")) return "collection_type";
    if (strstr(msg, "requires a Map")) return "collection_type";
    if (strstr(msg, "requires a Set")) return "collection_type";
    if (strstr(msg, "cannot mutate")) return "immutable_mutation";
    if (strstr(msg, "returns Nothing")) return "nothing_value";
    if (strstr(msg, "does not return a value")) return "nothing_value";
    if (strstr(msg, "Nothing function")) return "nothing_value";
    if (strstr(msg, "bare 'give'")) return "return_type";
    if (strstr(msg, "cannot display")) return "nothing_value";
    if (strstr(msg, "outside a loop")) return "loop_control";
    if (strstr(msg, "outside a function")) return "return_context";
    if (strstr(msg, "cannot infer")) return "empty_literal";
    return "semantic";
}

static void dump_semantics(const char *path) {
    printf("FILE %s\n", path);
    char *mod_err = NULL;
    AstNode *program = modules_load_program(path, &mod_err);
    if (!program) {
        printf("SEMERR parse\n");
        if (mod_err) fprintf(stderr, "%s\n", mod_err);
        modules_error_free(mod_err);
        return;
    }
    modules_error_free(mod_err);

    SemAnalyzer *sa = sem_new(path);
    int ok = sem_analyze(sa, program);
    if (!ok) {
        const char *msg = sem_error_count(sa) > 0 ? sem_error(sa, 0) : "";
        printf("SEMERR %s\n", error_class(msg));
    } else {
        int n = 0;
        char **records = sem_reference_records(sa, &n);
        for (int i = 0; i < n; i++) {
            printf("%s\n", records[i]);
            free(records[i]);
        }
        free(records);
    }
    sem_free(sa);
    ast_free(program);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <file.suru>...\n", argv[0]);
        return 2;
    }
    for (int i = 1; i < argc; i++) dump_semantics(argv[i]);
    return 0;
}
