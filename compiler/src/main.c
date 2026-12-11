#include <stdio.h>
#include <string.h>
#include "suru/lexer.h"
#include "suru/parser.h"
#include "suru/ast.h"
#include "suru/semantic.h"

#define SURU_VERSION "0.1.0"

static int cmd_tokens(const char *path) {
    Lexer *l = lexer_open(path);
    if (!l) {
        fprintf(stderr, "suru: cannot open '%s'\n", path);
        return 1;
    }
    Token t;
    int failed = 0;
    for (;;) {
        t = lexer_next(l);
        if (t.type == TOK_ERROR) {
            const char *err = lexer_error(l);
            fprintf(stderr, "%s:%d:%d: error: %s\n",
                    path, t.line, t.column, err ? err : "lexical error");
            failed = 1;
            break;
        }
        printf("%d:%d %s", t.line, t.column, token_type_to_string(t.type));
        if (t.type == TOK_INT) printf(" %ld", t.value.int_val);
        else if (t.type == TOK_IDENT || t.type == TOK_TEXT)
            printf(" '%s'", t.value.str_val);
        printf("\n");
        token_free(&t);
        if (t.type == TOK_EOF) break;
    }
    lexer_close(l);
    return failed;
}

/* Parse and analyze; report syntax and semantic errors.
 * Exit 0 = OK, 1 = error. */
static int cmd_check(const char *path) {
    Parser *p = parser_open(path);
    if (!p) {
        fprintf(stderr, "suru: cannot open '%s'\n", path);
        return 1;
    }
    AstNode *program = parser_parse_program(p);
    if (!program) {
        fprintf(stderr, "%s:%d:%d: error: %s\n",
                path, parser_error_line(p), parser_error_column(p),
                parser_error(p));
        parser_close(p);
        return 1;
    }
    parser_close(p);

    SemAnalyzer *sa = sem_new(path);
    int valid = sem_analyze(sa, program);
    for (int i = 0; i < sem_error_count(sa); i++) {
        fprintf(stderr, "%s\n", sem_error(sa, i));
    }
    sem_free(sa);
    ast_free(program);
    return valid ? 0 : 1;
}

static void usage(FILE *out) {
    fprintf(out,
        "suru %s - the SURU language compiler\n"
        "\n"
        "Usage:\n"
        "  suru version            Print the compiler version\n"
        "  suru tokens <file>      Tokenize a .suru file (debug)\n"
        "  suru check <file>       Parse and validate (syntax + semantics)\n"
        "  suru build <file>       Compile to a native executable (not yet implemented)\n"
        "  suru run <file>         Build and run (not yet implemented)\n",
        SURU_VERSION);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    if (strcmp(argv[1], "version") == 0) {
        printf("suru %s\n", SURU_VERSION);
        return 0;
    }
    if (strcmp(argv[1], "tokens") == 0) {
        if (argc != 3) { usage(stderr); return 2; }
        return cmd_tokens(argv[2]);
    }
    if (strcmp(argv[1], "check") == 0) {
        if (argc != 3) { usage(stderr); return 2; }
        return cmd_check(argv[2]);
    }
    if (strcmp(argv[1], "build") == 0 ||
        strcmp(argv[1], "run") == 0) {
        fprintf(stderr, "suru: '%s' is not implemented yet in version %s\n",
                argv[1], SURU_VERSION);
        return 1;
    }
    fprintf(stderr, "suru: unknown command '%s'\n", argv[1]);
    usage(stderr);
    return 2;
}