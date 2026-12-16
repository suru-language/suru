/*
 * c_parser_dump.c - canonical AST dump of the C reference parser.
 *
 * Prints one record per file in the same shape as the self-hosted parser
 * driver: `FILE <path>` then either `OK <sexpr>` or
 * `ERROR <line> <column>`. The S-expression uses the node kind as the head,
 * then quoted name/value/type/op where present, then line and column, then
 * children, all space-separated inside parentheses.
 */
#include "suru/parser.h"
#include "suru/ast.h"
#include <stdio.h>
#include <string.h>

static void put_escaped(const char *s) {
    if (!s) return;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '\n': fputs("\\n", stdout); break;
            case '\r': fputs("\\r", stdout); break;
            case '\t': fputs("\\t", stdout); break;
            case '\\': fputs("\\\\", stdout); break;
            case '"':  fputs("\\\"", stdout); break;
            default:   fputc(*p, stdout); break;
        }
    }
}

static void dump(const AstNode *n);

static void dump_attr(const char *label) {
    printf(" \"%s\"", label);
}

static void dump_children(AstNode **items, int count) {
    for (int i = 0; i < count; i++) {
        putchar(' ');
        dump(items[i]);
    }
}

static void dump(const AstNode *n) {
    if (!n) { fputs("nil", stdout); return; }
    printf("(%s", ast_kind_to_string(n->kind));
    switch (n->kind) {
        case AST_PROGRAM:
            printf(" %d %d", n->line, n->column);
            dump_children(n->functions, n->n_functions);
            dump_children(n->body, n->n_body);
            break;
        case AST_FUNC_DECL:
            if (n->name) dump_attr(n->name);
            printf(" %d %d", n->line, n->column);
            if (n->ret_type != TYPE_NOTHING) {
                putchar(' ');
                putchar('"');
                fputs(suru_type_to_string(n->ret_type), stdout);
                putchar('"');
            }
            dump_children(n->params, n->n_params);
            dump_children(n->body, n->n_body);
            break;
        case AST_PARAM:
            if (n->name) dump_attr(n->name);
            printf(" \"%s\" %d %d", suru_type_to_string(n->param_type),
                   n->line, n->column);
            break;
        case AST_VAR_DECL:
            if (n->name) dump_attr(n->name);
            printf(" \"%s\" %d %d ", n->mutable_ ? "vary" : "hold",
                   n->line, n->column);
            dump(n->init);
            break;
        case AST_ASSIGN:
            if (n->target) dump_attr(n->target);
            printf(" %d %d ", n->line, n->column);
            dump(n->expr);
            break;
        case AST_SHOW:
        case AST_GIVE:
            printf(" %d %d", n->line, n->column);
            if (n->expr) { putchar(' '); dump(n->expr); }
            break;
        case AST_CHOOSE:
            printf(" %d %d", n->line, n->column);
            dump_children(n->arms, n->n_arms);
            break;
        case AST_WHEN_ARM:
        case AST_REPEAT:
            printf(" %d %d ", n->line, n->column);
            dump(n->cond);
            dump_children(n->body, n->n_body);
            break;
        case AST_OTHERWISE_ARM:
            printf(" %d %d", n->line, n->column);
            dump_children(n->body, n->n_body);
            break;
        case AST_EACH:
            if (n->name) dump_attr(n->name);
            printf(" %d %d ", n->line, n->column);
            dump(n->expr);
            dump_children(n->body, n->n_body);
            break;
        case AST_LEAVE:
        case AST_SKIP:
            printf(" %d %d", n->line, n->column);
            break;
        case AST_INVOKE:
        case AST_CALL_EXPR:
            if (n->name) dump_attr(n->name);
            printf(" %d %d", n->line, n->column);
            dump_children(n->args, n->n_args);
            break;
        case AST_LIST_LIT:
        case AST_SET_LIT:
            printf(" %d %d", n->line, n->column);
            dump_children(n->args, n->n_args);
            break;
        case AST_MAP_LIT:
            printf(" %d %d", n->line, n->column);
            dump_children(n->args, n->n_args);
            break;
        case AST_MAP_ENTRY:
            printf(" %d %d ", n->line, n->column);
            dump(n->lhs);
            putchar(' ');
            dump(n->rhs);
            break;
        case AST_EMPTY_COLLECTION:
            printf(" \"%s\" %d %d", suru_type_to_string(n->collection_type),
                   n->line, n->column);
            break;
        case AST_LIST_INDEX:
            printf(" %d %d ", n->line, n->column);
            dump(n->lhs);
            putchar(' ');
            dump(n->rhs);
            break;
        case AST_BINARY:
            printf(" \"%s\" %d %d ", suru_op_to_string(n->op), n->line, n->column);
            dump(n->lhs);
            putchar(' ');
            dump(n->rhs);
            break;
        case AST_UNARY:
            printf(" \"%s\" %d %d ", suru_op_to_string(n->op), n->line, n->column);
            dump(n->operand);
            break;
        case AST_IDENT:
            if (n->ident_name) dump_attr(n->ident_name);
            printf(" %d %d", n->line, n->column);
            break;
        case AST_INT_LIT:
            printf(" \"%ld\" %d %d", n->int_value, n->line, n->column);
            break;
        case AST_TEXT_LIT:
            fputs(" \"", stdout);
            put_escaped(n->text_value);
            printf("\" %d %d", n->line, n->column);
            break;
        case AST_BOOL_LIT:
            printf(" \"%s\" %d %d", n->bool_value ? "true" : "false",
                   n->line, n->column);
            break;
        default:
            printf(" %d %d", n->line, n->column);
            break;
    }
    putchar(')');
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <file.suru>...\n", argv[0]);
        return 2;
    }
    for (int i = 1; i < argc; i++) {
        printf("FILE %s\n", argv[i]);
        Parser *p = parser_open(argv[i]);
        if (!p) { puts("ERROR 0 0"); continue; }
        AstNode *prog = parser_parse_program(p);
        if (!prog) {
            printf("ERROR %d %d\n", parser_error_line(p), parser_error_column(p));
        } else {
            fputs("OK ", stdout);
            dump(prog);
            putchar('\n');
            ast_free(prog);
        }
        parser_close(p);
    }
    return 0;
}
