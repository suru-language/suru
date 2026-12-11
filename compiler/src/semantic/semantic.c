#include "suru/semantic.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

/* ------------------------------------------------------------------ */
/*  Symbol tables                                                       */
/* ------------------------------------------------------------------ */
typedef struct Symbol {
    char *name;
    int mutable_;       /* 1 for 'vary', 0 for 'hold' */
    SuruType type;
    struct Symbol *next;
} Symbol;

typedef struct Scope {
    Symbol *vars;
    struct Scope *parent;
} Scope;

typedef struct FnInfo {
    char *name;
    struct FnInfo *next;
} FnInfo;

struct SemAnalyzer {
    const char *file;
    Scope *scope;        /* current scope chain head */
    FnInfo *functions;   /* all declared functions   */
    char **errors;
    int n_errors;
    int cap_errors;
};

static void set_error(SemAnalyzer *sa, int line, int col, const char *fmt, ...) {
    char detail[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(detail, sizeof(detail), fmt, args);
    va_end(args);

    if (sa->n_errors >= sa->cap_errors) {
        sa->cap_errors = sa->cap_errors ? sa->cap_errors * 2 : 16;
        sa->errors = (char **)realloc(sa->errors,
                                       (size_t)sa->cap_errors * sizeof(char *));
    }
    size_t len = strlen(sa->file) + strlen(detail) + 64;
    char *msg = (char *)malloc(len);
    snprintf(msg, len, "%s:%d:%d: %s", sa->file, line, col, detail);
    sa->errors[sa->n_errors++] = msg;
}

static Scope *scope_new(Scope *parent) {
    Scope *s = (Scope *)calloc(1, sizeof(Scope));
    s->parent = parent;
    s->vars = NULL;
    return s;
}

static void scope_free(Scope *s) {
    if (!s) return;
    Symbol *sym = s->vars;
    while (sym) {
        Symbol *next = sym->next;
        free(sym->name);
        free(sym);
        sym = next;
    }
    scope_free(s->parent);
    free(s);
}

static Symbol *scope_lookup(Scope *s, const char *name) {
    for (; s; s = s->parent) {
        for (Symbol *sym = s->vars; sym; sym = sym->next) {
            if (strcmp(sym->name, name) == 0) return sym;
        }
    }
    return NULL;
}

static int scope_declares_here(Scope *s, const char *name) {
    if (!s) return 0;
    for (Symbol *sym = s->vars; sym; sym = sym->next) {
        if (strcmp(sym->name, name) == 0) return 1;
    }
    return 0;
}

static void scope_add(Scope *s, const char *name, int mutable_, SuruType type) {
    Symbol *sym = (Symbol *)calloc(1, sizeof(Symbol));
    sym->name = suru_strdup(name);
    sym->mutable_ = mutable_;
    sym->type = type;
    sym->next = s->vars;
    s->vars = sym;
}

static int fn_exists(const FnInfo *fns, const char *name) {
    for (const FnInfo *f = fns; f; f = f->next) {
        if (strcmp(f->name, name) == 0) return 1;
    }
    return 0;
}

static void fn_add(FnInfo **fns, const char *name) {
    FnInfo *f = (FnInfo *)calloc(1, sizeof(FnInfo));
    f->name = suru_strdup(name);
    f->next = *fns;
    *fns = f;
}

static void fns_free(FnInfo *fns) {
    while (fns) {
        FnInfo *next = fns->next;
        free(fns->name);
        free(fns);
        fns = next;
    }
}

/* ------------------------------------------------------------------ */
/*  Public API                                                          */
/* ------------------------------------------------------------------ */
SemAnalyzer *sem_new(const char *file_name) {
    SemAnalyzer *sa = (SemAnalyzer *)calloc(1, sizeof(SemAnalyzer));
    sa->file = file_name ? file_name : "<input>";
    return sa;
}

void sem_free(SemAnalyzer *sa) {
    if (!sa) return;
    scope_free(sa->scope);
    fns_free(sa->functions);
    for (int i = 0; i < sa->n_errors; i++) free(sa->errors[i]);
    free(sa->errors);
    free(sa);
}

int sem_error_count(const SemAnalyzer *sa) { return sa->n_errors; }

const char *sem_error(const SemAnalyzer *sa, int index) {
    if (!sa || index < 0 || index >= sa->n_errors) return "";
    return sa->errors[index];
}

int sem_ok(const SemAnalyzer *sa) { return sa->n_errors == 0; }

const char *suru_type_to_string(SuruType type) {
    switch (type) {
        case TYPE_INT:  return "Int";
        case TYPE_TEXT: return "Text";
        case TYPE_BOOL: return "Bool";
        default:        return "<error>";
    }
}

/* ------------------------------------------------------------------ */
/*  Analysis                                                            */
/* ------------------------------------------------------------------ */
static SuruType type_of_expr(SemAnalyzer *sa, const AstNode *expr);

static SuruType type_of_binary(SemAnalyzer *sa, const AstNode *node,
                               SuruType lt, SuruType rt) {
    if (lt == TYPE_ERROR || rt == TYPE_ERROR) return TYPE_ERROR;

    switch (node->op) {
        case OP_PLUS: case OP_MINUS: case OP_TIMES:
        case OP_DIVIDED_BY: case OP_REMAINDER_OF:
            if (lt != TYPE_INT || rt != TYPE_INT) {
                set_error(sa, node->line, node->column,
                          "'%s' requires Int operands (got %s and %s)",
                          suru_op_to_string(node->op),
                          suru_type_to_string(lt), suru_type_to_string(rt));
                return TYPE_ERROR;
            }
            return TYPE_INT;

        case OP_ABOVE: case OP_BELOW: case OP_AT_LEAST: case OP_AT_MOST:
            if (lt != TYPE_INT || rt != TYPE_INT) {
                set_error(sa, node->line, node->column,
                          "'%s' requires Int operands (got %s and %s)",
                          suru_op_to_string(node->op),
                          suru_type_to_string(lt), suru_type_to_string(rt));
                return TYPE_ERROR;
            }
            return TYPE_BOOL;

        case OP_IS: case OP_DIFFERS_FROM:
            if (lt != rt) {
                set_error(sa, node->line, node->column,
                          "'%s' requires operands of the same type (got %s and %s)",
                          suru_op_to_string(node->op),
                          suru_type_to_string(lt), suru_type_to_string(rt));
                return TYPE_ERROR;
            }
            return TYPE_BOOL;

        case OP_AND: case OP_OR:
            if (lt != TYPE_BOOL || rt != TYPE_BOOL) {
                set_error(sa, node->line, node->column,
                          "'%s' requires Bool operands (got %s and %s)",
                          suru_op_to_string(node->op),
                          suru_type_to_string(lt), suru_type_to_string(rt));
                return TYPE_ERROR;
            }
            return TYPE_BOOL;

        default:
            return TYPE_ERROR;
    }
}

static SuruType type_of_expr(SemAnalyzer *sa, const AstNode *expr) {
    if (!expr) return TYPE_ERROR;

    switch (expr->kind) {
        case AST_INT_LIT:  return TYPE_INT;
        case AST_TEXT_LIT: return TYPE_TEXT;
        case AST_BOOL_LIT: return TYPE_BOOL;

        case AST_IDENT: {
            Symbol *sym = scope_lookup(sa->scope, expr->ident_name);
            if (!sym) {
                set_error(sa, expr->line, expr->column,
                          "undefined identifier '%s'", expr->ident_name);
                return TYPE_ERROR;
            }
            return sym->type;
        }

        case AST_UNARY: {
            SuruType t = type_of_expr(sa, expr->operand);
            if (t == TYPE_ERROR) return TYPE_ERROR;
            if (expr->op == OP_NOT) {
                if (t != TYPE_BOOL) {
                    set_error(sa, expr->line, expr->column,
                              "'not' requires a Bool operand (got %s)",
                              suru_type_to_string(t));
                    return TYPE_ERROR;
                }
                return TYPE_BOOL;
            }
            if (expr->op == OP_MINUS) {
                if (t != TYPE_INT) {
                    set_error(sa, expr->line, expr->column,
                              "unary 'minus' requires an Int operand (got %s)",
                              suru_type_to_string(t));
                    return TYPE_ERROR;
                }
                return TYPE_INT;
            }
            return TYPE_ERROR;
        }

        case AST_BINARY: {
            SuruType lt = type_of_expr(sa, expr->lhs);
            SuruType rt = type_of_expr(sa, expr->rhs);
            return type_of_binary(sa, expr, lt, rt);
        }

        default:
            set_error(sa, expr->line, expr->column,
                      "unsupported expression");
            return TYPE_ERROR;
    }
}

static void check_stmts(SemAnalyzer *sa, AstNode **stmts, int n);

static void check_arm(SemAnalyzer *sa, const AstNode *arm) {
    /* Each arm gets its own scope. */
    Scope *saved = sa->scope;
    sa->scope = scope_new(saved);

    if (arm->kind == AST_WHEN_ARM) {
        SuruType ct = type_of_expr(sa, arm->cond);
        if (ct != TYPE_BOOL && ct != TYPE_ERROR) {
            set_error(sa, arm->cond->line, arm->cond->column,
                      "'when' condition must be Bool (got %s)",
                      suru_type_to_string(ct));
        }
    }
    check_stmts(sa, arm->body, arm->n_body);

    Scope *top = sa->scope;
    sa->scope = top->parent;
    top->parent = NULL;
    scope_free(top);
}

static void check_stmt(SemAnalyzer *sa, const AstNode *stmt) {
    switch (stmt->kind) {
        case AST_VAR_DECL: {
            /* initializer cannot see the variable being declared */
            SuruType t = type_of_expr(sa, stmt->init);
            if (scope_declares_here(sa->scope, stmt->name)) {
                set_error(sa, stmt->line, stmt->column,
                          "variable '%s' is already declared in this scope",
                          stmt->name);
                return;
            }
            scope_add(sa->scope, stmt->name, stmt->mutable, t);
            break;
        }
        case AST_ASSIGN: {
            Symbol *sym = scope_lookup(sa->scope, stmt->target);
            SuruType t = type_of_expr(sa, stmt->expr);
            if (!sym) {
                set_error(sa, stmt->line, stmt->column,
                          "cannot assign to undeclared variable '%s'",
                          stmt->target);
                break;
            }
            if (!sym->mutable_) {
                set_error(sa, stmt->line, stmt->column,
                          "cannot assign to immutable variable '%s' "
                          "(declared with 'hold')", stmt->target);
                break;
            }
            if (t != TYPE_ERROR && sym->type != TYPE_ERROR &&
                t != sym->type) {
                set_error(sa, stmt->line, stmt->column,
                          "type mismatch in assignment to '%s' "
                          "(expected %s, got %s)",
                          stmt->target,
                          suru_type_to_string(sym->type),
                          suru_type_to_string(t));
            }
            break;
        }
        case AST_SHOW: {
            (void)type_of_expr(sa, stmt->expr);
            break;
        }
        case AST_INVOKE: {
            if (!fn_exists(sa->functions, stmt->name)) {
                set_error(sa, stmt->line, stmt->column,
                          "invoke of undefined function '%s'", stmt->name);
            }
            break;
        }
        case AST_CHOOSE: {
            for (int i = 0; i < stmt->n_arms; i++) {
                check_arm(sa, stmt->arms[i]);
            }
            break;
        }
        default:
            /* Programs are not statements; ignore defensively. */
            break;
    }
}

static void check_stmts(SemAnalyzer *sa, AstNode **stmts, int n) {
    for (int i = 0; i < n; i++) {
        check_stmt(sa, stmts[i]);
    }
}

int sem_analyze(SemAnalyzer *sa, const AstNode *program) {
    if (!program || program->kind != AST_PROGRAM) {
        set_error(sa, 0, 0, "internal error: not a program");
        return 0;
    }

    /* Register all functions first (forward references allowed). */
    int n_main = 0;
    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn = program->functions[i];
        if (fn_exists(sa->functions, fn->name)) {
            set_error(sa, fn->line, fn->column,
                      "duplicate function '%s'", fn->name);
        } else {
            fn_add(&sa->functions, fn->name);
        }
        if (strcmp(fn->name, "main") == 0) n_main++;
    }

    /* Entry-point rule: exactly one 'main'. */
    if (n_main == 0) {
        set_error(sa, 1, 1,
                  "program has no entry point: exactly one function "
                  "'main' is required");
    } else if (n_main > 1) {
        /* duplicate 'main' already reported above; keep this quiet */
    }

    /* Body checking with fresh global scope per function. */
    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn = program->functions[i];
        sa->scope = scope_new(NULL);
        check_stmts(sa, fn->body, fn->n_body);
        scope_free(sa->scope);
        sa->scope = NULL;
    }

    (void)n_main;
    return sa->n_errors == 0;
}
