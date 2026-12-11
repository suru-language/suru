#include "suru/ast.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/*  Internal helpers                                                    */
/* ------------------------------------------------------------------ */
static AstNode *node_new(AstKind kind, int line, int column) {
    AstNode *n = (AstNode *)calloc(1, sizeof(AstNode));
    n->kind = kind;
    n->line = line;
    n->column = column;
    return n;
}

static char *dup_str(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *out = (char *)malloc(len);
    if (out) memcpy(out, s, len);
    return out;
}

/* Internal helper for callers needing an owned copy of a token string. */
char *suru_strdup(const char *s) {
    return dup_str(s);
}

static AstNode **list_new(void) {
    return (AstNode **)calloc(4, sizeof(AstNode *));
}

static void list_push(AstNode ***list, int *count, int *cap, AstNode *item) {
    if (*count >= *cap) {
        *cap = *cap ? *cap * 2 : 4;
        *list = (AstNode **)realloc(*list, (size_t)(*cap) * sizeof(AstNode *));
    }
    (*list)[(*count)++] = item;
}

/* ------------------------------------------------------------------ */
/*  Constructors                                                        */
/* ------------------------------------------------------------------ */
AstNode *ast_program_new(void) {
    return node_new(AST_PROGRAM, 0, 0);
}

AstNode *ast_func_new(const char *name, int line, int column) {
    AstNode *n = node_new(AST_FUNC_DECL, line, column);
    n->name = dup_str(name);
    return n;
}

AstNode *ast_var_new(const char *name, int mutable_, AstNode *init,
                     int line, int column) {
    AstNode *n = node_new(AST_VAR_DECL, line, column);
    n->name = dup_str(name);
    n->mutable = mutable_;
    n->init = init;
    return n;
}

AstNode *ast_assign_new(const char *target, AstNode *value,
                        int line, int column) {
    AstNode *n = node_new(AST_ASSIGN, line, column);
    n->target = dup_str(target);
    n->expr = value;
    return n;
}

AstNode *ast_show_new(AstNode *expr, int line, int column) {
    AstNode *n = node_new(AST_SHOW, line, column);
    n->expr = expr;
    return n;
}

AstNode *ast_choose_new(AstNode **arms, int n_arms, int line, int column) {
    AstNode *n = node_new(AST_CHOOSE, line, column);
    n->arms = arms;
    n->n_arms = n_arms;
    return n;
}

AstNode *ast_when_new(AstNode *cond, AstNode **body, int n_body,
                      int line, int column) {
    AstNode *n = node_new(AST_WHEN_ARM, line, column);
    n->cond = cond;
    n->body = body;
    n->n_body = n_body;
    return n;
}

AstNode *ast_otherwise_new(AstNode **body, int n_body, int line, int column) {
    AstNode *n = node_new(AST_OTHERWISE_ARM, line, column);
    n->body = body;
    n->n_body = n_body;
    return n;
}

AstNode *ast_invoke_new(const char *callee, int line, int column) {
    AstNode *n = node_new(AST_INVOKE, line, column);
    n->name = dup_str(callee);
    return n;
}

AstNode *ast_binary_new(SuruOp op, AstNode *lhs, AstNode *rhs,
                        int line, int column) {
    AstNode *n = node_new(AST_BINARY, line, column);
    n->op = op;
    n->lhs = lhs;
    n->rhs = rhs;
    return n;
}

AstNode *ast_unary_new(SuruOp op, AstNode *operand, int line, int column) {
    AstNode *n = node_new(AST_UNARY, line, column);
    n->op = op;
    n->operand = operand;
    return n;
}

AstNode *ast_ident_new(const char *name, int line, int column) {
    AstNode *n = node_new(AST_IDENT, line, column);
    n->ident_name = dup_str(name);
    return n;
}

AstNode *ast_int_new(long value, int line, int column) {
    AstNode *n = node_new(AST_INT_LIT, line, column);
    n->int_value = value;
    return n;
}

AstNode *ast_text_new(char *value, int line, int column) {
    AstNode *n = node_new(AST_TEXT_LIT, line, column);
    n->text_value = value; /* takes ownership */
    return n;
}

AstNode *ast_bool_new(int value, int line, int column) {
    AstNode *n = node_new(AST_BOOL_LIT, line, column);
    n->bool_value = value;
    return n;
}

/* ------------------------------------------------------------------ */
/*  Child list management                                               */
/* ------------------------------------------------------------------ */
void ast_add_function(AstNode *program, AstNode *fn) {
    /* reuse n_functions with functions list; track capacity implicitly */
    static int dummy;
    (void)dummy;
    /* We store capacity in a hidden field: reuse n_arms? No.
       Simplest: grow by realloc using count stored externally.
       We instead store capacity in the unused `mutable` field? No.
       Use a parallel approach: list_push needs capacity; store it in
       the node by allocating with capacity encoded in n_functions*2. */
    /* Simpler correct approach below. */
    int cap = program->n_functions ? 0 : 0;
    (void)cap;
    /* fall through to generic push with capacity derived from allocation */
    if (!program->functions) {
        program->functions = list_new();
    }
    /* We track capacity by doubling when n_functions is a power of two. */
    /* To keep this simple and correct, store capacity in a static map is
       overkill; instead always realloc to n_functions+1. O(n^2) but fine
       for 0.1 program sizes. */
    program->functions = (AstNode **)realloc(
        program->functions, (size_t)(program->n_functions + 1) * sizeof(AstNode *));
    program->functions[program->n_functions++] = fn;
}

void ast_add_body_stmt(AstNode *node, AstNode *stmt) {
    if (!node->body) {
        node->body = list_new();
    }
    /* O(n^2) growth acceptable for 0.1 */
    node->body = (AstNode **)realloc(
        node->body, (size_t)(node->n_body + 1) * sizeof(AstNode *));
    node->body[node->n_body++] = stmt;
}

void ast_add_arm(AstNode *choose, AstNode *arm) {
    if (!choose->arms) {
        choose->arms = list_new();
    }
    choose->arms = (AstNode **)realloc(
        choose->arms, (size_t)(choose->n_arms + 1) * sizeof(AstNode *));
    choose->arms[choose->n_arms++] = arm;
}

/* ------------------------------------------------------------------ */
/*  Free                                                                */
/* ------------------------------------------------------------------ */
void ast_free(AstNode *n) {
    if (!n) return;

    free(n->name);
    free(n->target);
    free(n->ident_name);
    free(n->text_value);

    for (int i = 0; i < n->n_functions; i++) ast_free(n->functions[i]);
    free(n->functions);

    for (int i = 0; i < n->n_body; i++) ast_free(n->body[i]);
    free(n->body);

    for (int i = 0; i < n->n_arms; i++) ast_free(n->arms[i]);
    free(n->arms);

    ast_free(n->init);
    ast_free(n->expr);
    ast_free(n->cond);
    ast_free(n->lhs);
    ast_free(n->rhs);
    ast_free(n->operand);

    free(n);
}

/* ------------------------------------------------------------------ */
/*  Names                                                               */
/* ------------------------------------------------------------------ */
const char *ast_kind_to_string(AstKind kind) {
    switch (kind) {
        case AST_PROGRAM:       return "PROGRAM";
        case AST_FUNC_DECL:     return "FUNC_DECL";
        case AST_VAR_DECL:      return "VAR_DECL";
        case AST_ASSIGN:        return "ASSIGN";
        case AST_SHOW:          return "SHOW";
        case AST_CHOOSE:        return "CHOOSE";
        case AST_WHEN_ARM:      return "WHEN";
        case AST_OTHERWISE_ARM: return "OTHERWISE";
        case AST_INVOKE:        return "INVOKE";
        case AST_BINARY:        return "BINARY";
        case AST_UNARY:         return "UNARY";
        case AST_IDENT:         return "IDENT";
        case AST_INT_LIT:       return "INT_LIT";
        case AST_TEXT_LIT:      return "TEXT_LIT";
        case AST_BOOL_LIT:      return "BOOL_LIT";
        default:                return "<unknown>";
    }
}

const char *suru_op_to_string(SuruOp op) {
    switch (op) {
        case OP_PLUS:         return "plus";
        case OP_MINUS:        return "minus";
        case OP_TIMES:        return "times";
        case OP_DIVIDED_BY:   return "divided by";
        case OP_REMAINDER_OF: return "remainder of";
        case OP_ABOVE:        return "above";
        case OP_BELOW:        return "below";
        case OP_AT_LEAST:     return "at least";
        case OP_AT_MOST:      return "at most";
        case OP_IS:           return "is";
        case OP_DIFFERS_FROM: return "differs from";
        case OP_AND:          return "and";
        case OP_OR:           return "or";
        case OP_NOT:          return "not";
        default:              return "<none>";
    }
}

/* ------------------------------------------------------------------ */
/*  Debug dump                                                          */
/* ------------------------------------------------------------------ */
static void dump_indent(int indent) {
    for (int i = 0; i < indent; i++) fputs("  ", stdout);
}

void ast_dump(const AstNode *n, int indent) {
    if (!n) return;
    dump_indent(indent);
    printf("%s (%d:%d)", ast_kind_to_string(n->kind), n->line, n->column);
    switch (n->kind) {
        case AST_FUNC_DECL:
            printf(" '%s'", n->name);
            break;
        case AST_VAR_DECL:
            printf(" %s '%s'", n->mutable ? "vary" : "hold", n->name);
            break;
        case AST_ASSIGN:
            printf(" '%s'", n->target);
            break;
        case AST_INVOKE:
            printf(" '%s'", n->name);
            break;
        case AST_IDENT:
            printf(" '%s'", n->ident_name);
            break;
        case AST_INT_LIT:
            printf(" %ld", n->int_value);
            break;
        case AST_TEXT_LIT:
            printf(" \"%s\"", n->text_value);
            break;
        case AST_BOOL_LIT:
            printf(" %s", n->bool_value ? "true" : "false");
            break;
        case AST_BINARY:
        case AST_UNARY:
            printf(" op=%s", suru_op_to_string(n->op));
            break;
        default:
            break;
    }
    printf("\n");
    for (int i = 0; i < n->n_functions; i++) ast_dump(n->functions[i], indent + 1);
    for (int i = 0; i < n->n_body; i++) ast_dump(n->body[i], indent + 1);
    for (int i = 0; i < n->n_arms; i++) ast_dump(n->arms[i], indent + 1);
    ast_dump(n->cond, indent + 1);
    ast_dump(n->init, indent + 1);
    ast_dump(n->expr, indent + 1);
    ast_dump(n->lhs, indent + 1);
    ast_dump(n->rhs, indent + 1);
    ast_dump(n->operand, indent + 1);
}
