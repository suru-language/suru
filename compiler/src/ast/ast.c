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

/* C11-safe owned string copy (strdup is POSIX, not C11). */
char *suru_strdup(const char *s) {
    return dup_str(s);
}

/* ------------------------------------------------------------------ */
/*  List type helpers                                                   */
/* ------------------------------------------------------------------ */
/* ------------------------------------------------------------------ */
/*  Constructors                                                        */
/* ------------------------------------------------------------------ */
AstNode *ast_program_new(void) {
    return node_new(AST_PROGRAM, 0, 0);
}

AstNode *ast_use_new(const char *module, int line, int column) {
    AstNode *n = node_new(AST_USE, line, column);
    n->name = dup_str(module);
    return n;
}

AstNode *ast_func_new(const char *name, int line, int column) {
    AstNode *n = node_new(AST_FUNC_DECL, line, column);
    n->name = dup_str(name);
    n->ret_type = TYPE_NOTHING;
    return n;
}

AstNode *ast_param_new(const char *name, SuruType type, int line, int column) {
    AstNode *n = node_new(AST_PARAM, line, column);
    n->name = dup_str(name);
    n->param_type = type;
    return n;
}

AstNode *ast_var_new(const char *name, int mutable_, AstNode *init,
                     int line, int column) {
    AstNode *n = node_new(AST_VAR_DECL, line, column);
    n->name = dup_str(name);
    n->mutable_ = mutable_;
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

AstNode *ast_give_new(AstNode *expr, int line, int column) {
    AstNode *n = node_new(AST_GIVE, line, column);
    n->expr = expr; /* NULL for bare give */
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

AstNode *ast_repeat_new(AstNode *cond, AstNode **body, int n_body,
                        int line, int column) {
    AstNode *n = node_new(AST_REPEAT, line, column);
    n->cond = cond;
    n->body = body;
    n->n_body = n_body;
    return n;
}

AstNode *ast_each_new(const char *var_name, AstNode *collection,
                      AstNode **body, int n_body, int line, int column) {
    AstNode *n = node_new(AST_EACH, line, column);
    n->name = dup_str(var_name);
    n->expr = collection;
    n->body = body;
    n->n_body = n_body;
    return n;
}

AstNode *ast_leave_new(int line, int column) {
    return node_new(AST_LEAVE, line, column);
}

AstNode *ast_skip_new(int line, int column) {
    return node_new(AST_SKIP, line, column);
}

AstNode *ast_invoke_new(const char *callee, AstNode **args, int n_args,
                        int line, int column) {
    AstNode *n = node_new(AST_INVOKE, line, column);
    n->name = dup_str(callee);
    n->args = args;
    n->n_args = n_args;
    return n;
}

AstNode *ast_call_new(const char *callee, AstNode **args, int n_args,
                      int line, int column) {
    AstNode *n = node_new(AST_CALL_EXPR, line, column);
    n->name = dup_str(callee);
    n->args = args;
    n->n_args = n_args;
    return n;
}

AstNode *ast_list_new(AstNode **elements, int n_elements,
                      int line, int column) {
    AstNode *n = node_new(AST_LIST_LIT, line, column);
    n->args = elements;
    n->n_args = n_elements;
    return n;
}

AstNode *ast_list_index_new(AstNode *collection, AstNode *index,
                            int line, int column) {
    AstNode *n = node_new(AST_LIST_INDEX, line, column);
    n->lhs = collection;
    n->rhs = index;
    return n;
}

AstNode *ast_map_new(AstNode **entries, int n_entries, int line, int column) {
    AstNode *n = node_new(AST_MAP_LIT, line, column);
    n->args = entries;
    n->n_args = n_entries;
    return n;
}

AstNode *ast_set_new(AstNode **elements, int n_elements, int line, int column) {
    AstNode *n = node_new(AST_SET_LIT, line, column);
    n->args = elements;
    n->n_args = n_elements;
    return n;
}

AstNode *ast_map_entry_new(AstNode *key, AstNode *value, int line, int column) {
    AstNode *n = node_new(AST_MAP_ENTRY, line, column);
    n->lhs = key;
    n->rhs = value;
    return n;
}

AstNode *ast_empty_collection_new(SuruType collection_type,
                                  int line, int column) {
    AstNode *n = node_new(AST_EMPTY_COLLECTION, line, column);
    n->collection_type = collection_type;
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
    program->functions = (AstNode **)realloc(
        program->functions,
        (size_t)(program->n_functions + 1) * sizeof(AstNode *));
    program->functions[program->n_functions++] = fn;
}

void ast_add_use(AstNode *program, AstNode *use) {
    program->uses = (AstNode **)realloc(
        program->uses, (size_t)(program->n_uses + 1) * sizeof(AstNode *));
    program->uses[program->n_uses++] = use;
}
void ast_add_body_stmt(AstNode *node, AstNode *stmt) {
    node->body = (AstNode **)realloc(
        node->body, (size_t)(node->n_body + 1) * sizeof(AstNode *));
    node->body[node->n_body++] = stmt;
}

void ast_add_top_stmt(AstNode *program, AstNode *stmt) {
    /* same list as body (n_body on the program node) */
    ast_add_body_stmt(program, stmt);
}

void ast_add_arm(AstNode *choose, AstNode *arm) {
    choose->arms = (AstNode **)realloc(
        choose->arms, (size_t)(choose->n_arms + 1) * sizeof(AstNode *));
    choose->arms[choose->n_arms++] = arm;
}

void ast_add_param(AstNode *fn, AstNode *param) {
    fn->params = (AstNode **)realloc(
        fn->params, (size_t)(fn->n_params + 1) * sizeof(AstNode *));
    fn->params[fn->n_params++] = param;
}

void ast_add_arg(AstNode *call, AstNode *arg) {
    call->args = (AstNode **)realloc(
        call->args, (size_t)(call->n_args + 1) * sizeof(AstNode *));
    call->args[call->n_args++] = arg;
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

    for (int i = 0; i < n->n_uses; i++) ast_free(n->uses[i]);
    free(n->uses);

    for (int i = 0; i < n->n_params; i++) ast_free(n->params[i]);
    free(n->params);

    for (int i = 0; i < n->n_body; i++) ast_free(n->body[i]);
    free(n->body);

    for (int i = 0; i < n->n_arms; i++) ast_free(n->arms[i]);
    free(n->arms);

    for (int i = 0; i < n->n_args; i++) ast_free(n->args[i]);
    free(n->args);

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
        case AST_USE:           return "USE";
        case AST_FUNC_DECL:     return "FUNC_DECL";
        case AST_PARAM:         return "PARAM";
        case AST_VAR_DECL:      return "VAR_DECL";
        case AST_ASSIGN:        return "ASSIGN";
        case AST_SHOW:          return "SHOW";
        case AST_GIVE:          return "GIVE";
        case AST_CHOOSE:        return "CHOOSE";
        case AST_WHEN_ARM:      return "WHEN";
        case AST_OTHERWISE_ARM: return "OTHERWISE";
        case AST_REPEAT:        return "REPEAT";
        case AST_EACH:          return "EACH";
        case AST_LEAVE:         return "LEAVE";
        case AST_SKIP:          return "SKIP";
        case AST_INVOKE:        return "INVOKE";
        case AST_CALL_EXPR:     return "CALL";
        case AST_LIST_LIT:      return "LIST_LIT";
        case AST_LIST_INDEX:    return "LIST_INDEX";
        case AST_MAP_LIT:       return "MAP_LIT";
        case AST_SET_LIT:       return "SET_LIT";
        case AST_MAP_ENTRY:     return "MAP_ENTRY";
        case AST_EMPTY_COLLECTION: return "EMPTY_COLLECTION";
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
        case AST_PARAM:
            printf(" '%s' as %s", n->name, suru_type_to_string(n->param_type));
            break;
        case AST_VAR_DECL:
            printf(" %s '%s'", n->mutable_ ? "vary" : "hold", n->name);
            break;
        case AST_ASSIGN:
            printf(" '%s'", n->target);
            break;
        case AST_INVOKE:
        case AST_CALL_EXPR:
            printf(" '%s'(%d args)", n->name, n->n_args);
            break;
        case AST_LIST_LIT:
            printf(" (%d elements)", n->n_args);
            break;
        case AST_MAP_LIT:
            printf(" (%d entries)", n->n_args);
            break;
        case AST_SET_LIT:
            printf(" (%d elements)", n->n_args);
            break;
        case AST_EMPTY_COLLECTION:
            printf(" %s", suru_type_to_string(n->collection_type));
            break;
        case AST_EACH:
            printf(" each '%s'", n->name);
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
    for (int i = 0; i < n->n_params; i++) ast_dump(n->params[i], indent + 1);
    for (int i = 0; i < n->n_body; i++) ast_dump(n->body[i], indent + 1);
    for (int i = 0; i < n->n_arms; i++) ast_dump(n->arms[i], indent + 1);
    for (int i = 0; i < n->n_args; i++) ast_dump(n->args[i], indent + 1);
    ast_dump(n->cond, indent + 1);
    ast_dump(n->init, indent + 1);
    ast_dump(n->expr, indent + 1);
    ast_dump(n->lhs, indent + 1);
    ast_dump(n->rhs, indent + 1);
    ast_dump(n->operand, indent + 1);
}
