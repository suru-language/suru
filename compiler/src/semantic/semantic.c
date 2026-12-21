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
    int mutable_;       /* 1 for 'vary', 0 for 'hold' (+ params) */
    int is_global;      /* 1 for module-level variables */
    SuruType type;
    char *scope_path;   /* stable identity: scope path + name */
    struct Symbol *next;
} Symbol;

typedef struct Scope {
    Symbol *vars;
    struct Scope *parent;
    int path_len;      /* number of names from the program root */
    char *path;        /* canonical scope path, e.g. "$/f/$if1" */
} Scope;

typedef struct FnSig {
    char *name;
    SuruType ret_type;
    SuruType *param_types;
    int n_params;
    struct FnSig *next;
} FnSig;

struct SemAnalyzer {
    const char *file;
    Scope *scope;        /* current scope (chain head) */
    Scope *global_scope; /* module scope */
    FnSig *signatures;   /* hoisted function signatures */
    char **errors;
    int n_errors;
    int cap_errors;

    /* validation state */
    SuruType cur_ret;    /* return type of the function being checked */
    int in_function;     /* 1 inside a function, 0 at top level */
    int loop_depth;      /* nested loop depth (for leave/skip legality) */
    int in_top_level;    /* 1 while checking top-level statements */

    /* canonical semantic record: resolved identifier references */
    struct SemRef *refs;
    struct SemRef *refs_tail;
    int scope_counter;   /* disambiguates nested scope identities */
    int record_refs;     /* 0 while hoisting (avoids duplicate refs) */
};

/* ------------------------------------------------------------------ */
/*  Errors                                                              */
/* ------------------------------------------------------------------ */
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

/* ------------------------------------------------------------------ */
/*  Scopes                                                              */
/* ------------------------------------------------------------------ */
static Scope *scope_new(Scope *parent) {
    Scope *s = (Scope *)calloc(1, sizeof(Scope));
    s->parent = parent;
    s->vars = NULL;
    if (parent) {
        s->path_len = parent->path_len;
        s->path = suru_strdup(parent->path);
    } else {
        s->path_len = 0;
        s->path = suru_strdup("$");
    }
    return s;
}

static void scope_set_path(Scope *s, const char *suffix) {
    if (!s) return;
    size_t n = strlen(s->path) + strlen(suffix) + 2;
    char *next = (char *)malloc(n);
    if (!next) return;
    snprintf(next, n, "%s/%s", s->path, suffix);
    free(s->path);
    s->path = next;
    s->path_len++;
}

static void scope_free(Scope *s) {
    if (!s) return;
    Symbol *sym = s->vars;
    while (sym) {
        Symbol *next = sym->next;
        free(sym->name);
        free(sym->scope_path);
        free(sym);
        sym = next;
    }
    free(s->path);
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

static void scope_add(Scope *s, const char *name, int mutable_, int is_global,
                      SuruType type) {
    Symbol *sym = (Symbol *)calloc(1, sizeof(Symbol));
    sym->name = suru_strdup(name);
    sym->mutable_ = mutable_;
    sym->is_global = is_global;
    sym->type = type;
    size_t n = strlen(s->path) + strlen(name) + 2;
    sym->scope_path = (char *)malloc(n);
    if (sym->scope_path) snprintf(sym->scope_path, n, "%s.%s", s->path, name);
    sym->next = s->vars;
    s->vars = sym;
}

/* Identity of a resolved symbol (stable across implementations). */

/* Resolved identifier reference for the canonical semantic record. */
typedef struct SemRef {
    char *name;
    char *identity;
    char *type;
    char *kind;
    int line, column;
    struct SemRef *next;
} SemRef;

static void sem_ref_add(SemAnalyzer *sa, const AstNode *expr, Symbol *sym) {
    if (!sym || !sa->record_refs) return;
    SemRef *ref = (SemRef *)calloc(1, sizeof(SemRef));
    if (!ref) return;
    ref->name = suru_strdup(expr->ident_name);
    ref->identity = suru_strdup(sym->scope_path ? sym->scope_path
                                                : expr->ident_name);
    ref->type = suru_strdup(suru_type_to_string(sym->type));
    ref->kind = suru_strdup(sym->is_global ? (sym->mutable_ ? "global-vary"
                                                             : "global-hold")
                             : sym->mutable_ ? "local-vary" : "local-hold");
    ref->line = expr->line;
    ref->column = expr->column;
    if (sa->refs_tail) sa->refs_tail->next = ref;
    else sa->refs = ref;
    sa->refs_tail = ref;
}

/* Canonical semantic record lines, in source order. Caller frees each
 * returned string; count is stored in *out_count. */
char **sem_reference_records(const SemAnalyzer *sa, int *out_count) {
    int n = 0;
    for (const SemRef *r = sa->refs; r; r = r->next) n++;
    char **out = (char **)calloc((size_t)(n ? n : 1), sizeof(char *));
    if (out_count) *out_count = n;
    int i = 0;
    for (const SemRef *r = sa->refs; r; r = r->next) {
        size_t len = strlen(r->name) + strlen(r->identity) + strlen(r->type) +
                     strlen(r->kind) + 64;
        char *line = (char *)malloc(len);
        if (!line) continue;
        snprintf(line, len, "REF %s %s %s %s %d %d", r->kind, r->name,
                 r->identity, r->type, r->line, r->column);
        out[i++] = line;
    }
    return out;
}

/* ------------------------------------------------------------------ */
/*  Signatures                                                          */
/* ------------------------------------------------------------------ */
static FnSig *find_sig(FnSig *sigs, const char *name) {
    for (FnSig *s = sigs; s; s = s->next) {
        if (strcmp(s->name, name) == 0) return s;
    }
    return NULL;
}

static void sig_free_table(FnSig *sigs) {
    while (sigs) {
        FnSig *next = sigs->next;
        free(sigs->name);
        free(sigs->param_types);
        free(sigs);
        sigs = next;
    }
}

/* ------------------------------------------------------------------ */
/*  Public API                                                          */
/* ------------------------------------------------------------------ */
SemAnalyzer *sem_new(const char *file_name) {
    SemAnalyzer *sa = (SemAnalyzer *)calloc(1, sizeof(SemAnalyzer));
    sa->file = file_name ? file_name : "<input>";
    sa->global_scope = scope_new(NULL);
    sa->scope = sa->global_scope;
    sa->record_refs = 1;
    return sa;
}

void sem_free(SemAnalyzer *sa) {
    if (!sa) return;
    scope_free(sa->global_scope);
    sig_free_table(sa->signatures);
    for (int i = 0; i < sa->n_errors; i++) free(sa->errors[i]);
    free(sa->errors);
    SemRef *ref = sa->refs;
    while (ref) {
        SemRef *next = ref->next;
        free(ref->name);
        free(ref->identity);
        free(ref->type);
        free(ref->kind);
        free(ref);
        ref = next;
    }
    free(sa);
}

int sem_error_count(const SemAnalyzer *sa) { return sa->n_errors; }

const char *sem_error(const SemAnalyzer *sa, int index) {
    if (!sa || index < 0 || index >= sa->n_errors) return "";
    return sa->errors[index];
}

int sem_ok(const SemAnalyzer *sa) { return sa->n_errors == 0; }

/* ------------------------------------------------------------------ */
/*  Expression typing                                                   */
/* ------------------------------------------------------------------ */
static SuruType type_of_expr(SemAnalyzer *sa, const AstNode *expr);

static SuruType type_of_binary(SemAnalyzer *sa, const AstNode *node,
                               SuruType lt, SuruType rt) {
    if (lt == TYPE_ERROR || rt == TYPE_ERROR) return TYPE_ERROR;
    if (lt == TYPE_NOTHING || rt == TYPE_NOTHING) {
        set_error(sa, node->line, node->column,
                  "operator '%s' cannot be applied to a Nothing value",
                  suru_op_to_string(node->op));
        return TYPE_ERROR;
    }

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

/* Type a call (statement or expression). If want_value is 1, returns the
 * callee return type (TYPE_NOTHING if the callee returns nothing);
 * otherwise returns TYPE_NOTHING (statement position). */
/* Is this expression a mutable variable reference (vary binding)? */
static int is_mutable_target(SemAnalyzer *sa, const AstNode *expr,
                             const char *builtin) {
    if (!expr || expr->kind != AST_IDENT) {
        set_error(sa, expr ? expr->line : 0, expr ? expr->column : 0,
                  "'%s' requires a mutable 'vary' collection variable as its "
                  "first argument", builtin);
        return 0;
    }
    Symbol *sym = scope_lookup(sa->scope, expr->ident_name);
    if (!sym) {
        set_error(sa, expr->line, expr->column,
                  "undefined identifier '%s'", expr->ident_name);
        return 0;
    }
    if (!sym->mutable_) {
        set_error(sa, expr->line, expr->column,
                  "cannot mutate '%s': it is immutable (declared with 'hold', "
                  "a parameter, or an iteration variable)", expr->ident_name);
        return 0;
    }
    return 1;
}

static SuruType type_arg(SemAnalyzer *sa, const AstNode *call, int i) {
    return type_of_expr(sa, call->args[i]);
}

static SuruType type_of_builtin(SemAnalyzer *sa, const AstNode *call,
                                int want_value) {
    const char *name = call->name;
    int n = call->n_args;

    /* length: List|Map -> Int */
    if (strcmp(name, "length") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "length expects exactly 1 argument (a List or Map), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType t = type_arg(sa, call, 0);
        if (t == TYPE_ERROR) return TYPE_ERROR;
        if (!(suru_type_is_collection(t) ||
              suru_type_kind(t) == SURU_TYPE_TEXT)) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "length requires a collection or Text argument (got %s)",
                      suru_type_to_string(t));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_INT : TYPE_NOTHING;
    }

    /* contains: Map or Set, element -> Bool */
    if (strcmp(name, "contains") == 0) {
        if (n != 2) {
            set_error(sa, call->line, call->column,
                      "contains expects 2 arguments (a Map and a key), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType mt = type_arg(sa, call, 0);
        SuruType kt = type_arg(sa, call, 1);
        if (mt == TYPE_ERROR || kt == TYPE_ERROR) return TYPE_ERROR;
        SuruType want;
        if (suru_type_is_map(mt)) want = suru_type_key(mt);
        else if (suru_type_is_set(mt)) want = suru_type_element(mt);
        else {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "contains requires a Map or Set (got %s)",
                      suru_type_to_string(mt));
            return TYPE_ERROR;
        }
        if (kt != want) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "element type is %s, expected %s",
                      suru_type_to_string(kt), suru_type_to_string(want));
        }
        return want_value ? TYPE_BOOL : TYPE_NOTHING;
    }

    /* get: Map, key -> value */
    if (strcmp(name, "get") == 0) {
        if (n != 2) {
            set_error(sa, call->line, call->column,
                      "get expects 2 arguments (a Map and a key), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType mt = type_arg(sa, call, 0);
        SuruType kt = type_arg(sa, call, 1);
        if (mt == TYPE_ERROR || kt == TYPE_ERROR) return TYPE_ERROR;
        if (!suru_type_is_map(mt)) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "get requires a Map (got %s)", suru_type_to_string(mt));
            return TYPE_ERROR;
        }
        SuruType want = suru_type_key(mt);
        if (kt != want) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "map key has type %s, expected %s",
                      suru_type_to_string(kt), suru_type_to_string(want));
            return TYPE_ERROR;
        }
        return want_value ? suru_type_value(mt) : TYPE_NOTHING;
    }

    /* join: two or more Text values -> Text */
    if (strcmp(name, "join") == 0) {
        if (n < 2) {
            set_error(sa, call->line, call->column,
                      "join expects 2 or more Text arguments, got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        for (int i = 0; i < n; i++) {
            SuruType t = type_arg(sa, call, i);
            if (t == TYPE_ERROR) continue;
            if (suru_type_kind(t) != SURU_TYPE_TEXT) {
                set_error(sa, call->args[i]->line, call->args[i]->column,
                          "join requires Text arguments (got %s)",
                          suru_type_to_string(t));
            }
        }
        return want_value ? TYPE_TEXT : TYPE_NOTHING;
    }

    /* text_of: Int|Bool|Text -> Text */
    if (strcmp(name, "text_of") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "text_of expects 1 argument, got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType t = type_arg(sa, call, 0);
        if (t == TYPE_ERROR) return TYPE_ERROR;
        if (!(suru_type_is_scalar(t) || suru_type_kind(t) == SURU_TYPE_TEXT)) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "text_of accepts Int, Bool, or Text (got %s)",
                      suru_type_to_string(t));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_TEXT : TYPE_NOTHING;
    }

    /* at: Text, Int -> Text (one code point) */
    if (strcmp(name, "at") == 0) {
        if (n != 2) {
            set_error(sa, call->line, call->column,
                      "at expects 2 arguments (Text, index), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType tt = type_arg(sa, call, 0);
        SuruType it = type_arg(sa, call, 1);
        if (tt == TYPE_ERROR || it == TYPE_ERROR) return TYPE_ERROR;
        if (suru_type_kind(tt) != SURU_TYPE_TEXT) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "at requires a Text value (got %s)", suru_type_to_string(tt));
            return TYPE_ERROR;
        }
        if (it != TYPE_INT) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "text index must be Int (got %s)", suru_type_to_string(it));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_TEXT : TYPE_NOTHING;
    }

    /* gather: List of Text -> Text */
    if (strcmp(name, "gather") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "gather expects 1 argument (List of Text), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType lt = type_arg(sa, call, 0);
        if (lt == TYPE_ERROR) return TYPE_ERROR;
        if (!suru_type_is_list(lt) ||
            suru_type_kind(suru_type_element(lt)) != SURU_TYPE_TEXT) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "gather requires a List of Text (got %s)",
                      suru_type_to_string(lt));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_TEXT : TYPE_NOTHING;
    }

    /* read_text: Text path -> Text */
    if (strcmp(name, "read_text") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "read_text expects 1 argument (a path), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType pt = type_arg(sa, call, 0);
        if (pt == TYPE_ERROR) return TYPE_ERROR;
        if (suru_type_kind(pt) != SURU_TYPE_TEXT) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "read_text requires a Text path (got %s)",
                      suru_type_to_string(pt));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_TEXT : TYPE_NOTHING;
    }

    /* sorted / sorted_keys: deterministic ordered copy */
    if (strcmp(name, "sorted") == 0 || strcmp(name, "sorted_keys") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "%s expects 1 argument, got %d", name, n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType ct = type_arg(sa, call, 0);
        if (ct == TYPE_ERROR) return TYPE_ERROR;
        SuruType ordered;
        if (strcmp(name, "sorted") == 0) {
            if (!suru_type_is_set(ct)) {
                set_error(sa, call->args[0]->line, call->args[0]->column,
                          "sorted requires a Set (got %s)",
                          suru_type_to_string(ct));
                return TYPE_ERROR;
            }
            ordered = suru_type_element(ct);
        } else {
            if (!suru_type_is_map(ct)) {
                set_error(sa, call->args[0]->line, call->args[0]->column,
                          "sorted_keys requires a Map (got %s)",
                          suru_type_to_string(ct));
                return TYPE_ERROR;
            }
            ordered = suru_type_key(ct);
        }
        if (!(suru_type_is_scalar(ordered) ||
              suru_type_kind(ordered) == SURU_TYPE_TEXT)) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "%s requires Int, Bool, or Text %s (got %s)", name,
                      strcmp(name, "sorted") == 0 ? "elements" : "keys",
                      suru_type_to_string(ordered));
            return TYPE_ERROR;
        }
        return want_value ? suru_type_list(ordered) : TYPE_NOTHING;
    }

    /* union/intersection/difference: Set, Set -> new Set */
    if (strcmp(name, "union") == 0 || strcmp(name, "intersection") == 0 ||
        strcmp(name, "difference") == 0) {
        if (n != 2) {
            set_error(sa, call->line, call->column,
                      "%s expects 2 Set arguments, got %d", name, n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType at = type_arg(sa, call, 0);
        SuruType bt = type_arg(sa, call, 1);
        if (at == TYPE_ERROR || bt == TYPE_ERROR) return TYPE_ERROR;
        if (!suru_type_is_set(at) || !suru_type_is_set(bt)) {
            set_error(sa, call->line, call->column,
                      "%s requires two Set arguments (got %s and %s)", name,
                      suru_type_to_string(at), suru_type_to_string(bt));
            return TYPE_ERROR;
        }
        if (at != bt) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "%s operand type is %s, expected %s", name,
                      suru_type_to_string(bt), suru_type_to_string(at));
            return TYPE_ERROR;
        }
        return want_value ? at : TYPE_NOTHING;
    }

    /* add/discard: vary Set, value */
    if (strcmp(name, "add") == 0 || strcmp(name, "discard") == 0) {
        if (n != 2) {
            set_error(sa, call->line, call->column,
                      "%s expects 2 arguments (a Set and a value), got %d", name, n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType st = type_arg(sa, call, 0);
        SuruType vt = type_arg(sa, call, 1);
        if (st == TYPE_ERROR || vt == TYPE_ERROR) return TYPE_ERROR;
        if (!suru_type_is_set(st)) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "%s requires a Set (got %s)", name, suru_type_to_string(st));
            return TYPE_ERROR;
        }
        if (!is_mutable_target(sa, call->args[0], name)) return TYPE_ERROR;
        SuruType elem = suru_type_element(st);
        if (vt != elem) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "set element has type %s, expected %s",
                      suru_type_to_string(vt), suru_type_to_string(elem));
        }
        if (want_value) {
            set_error(sa, call->line, call->column,
                      "%s does not return a value", name);
            return TYPE_ERROR;
        }
        return TYPE_NOTHING;
    }

    /* append: vary List, value */
    if (strcmp(name, "append") == 0) {
        if (n != 2) {
            set_error(sa, call->line, call->column,
                      "append expects 2 arguments (a List and a value), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType lt = type_arg(sa, call, 0);
        SuruType vt = type_arg(sa, call, 1);
        if (lt == TYPE_ERROR || vt == TYPE_ERROR) return TYPE_ERROR;
        if (!suru_type_is_list(lt)) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "append requires a List (got %s)", suru_type_to_string(lt));
            return TYPE_ERROR;
        }
        if (!is_mutable_target(sa, call->args[0], "append")) return TYPE_ERROR;
        SuruType elem = suru_type_element(lt);
        if (vt != elem) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "list element has type %s, expected %s",
                      suru_type_to_string(vt), suru_type_to_string(elem));
        }
        if (want_value) {
            set_error(sa, call->line, call->column,
                      "append does not return a value");
            return TYPE_ERROR;
        }
        return TYPE_NOTHING;
    }

    /* insert: vary Map, key, value */
    if (strcmp(name, "insert") == 0) {
        if (n != 3) {
            set_error(sa, call->line, call->column,
                      "insert expects 3 arguments (a Map, key, value), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType mt = type_arg(sa, call, 0);
        SuruType kt = type_arg(sa, call, 1);
        SuruType vt = type_arg(sa, call, 2);
        if (mt == TYPE_ERROR || kt == TYPE_ERROR || vt == TYPE_ERROR)
            return TYPE_ERROR;
        if (!suru_type_is_map(mt)) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "insert requires a Map (got %s)", suru_type_to_string(mt));
            return TYPE_ERROR;
        }
        if (!is_mutable_target(sa, call->args[0], "insert")) return TYPE_ERROR;
        if (kt != suru_type_key(mt)) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "map key has type %s, expected %s",
                      suru_type_to_string(kt),
                      suru_type_to_string(suru_type_key(mt)));
        }
        if (vt != suru_type_value(mt)) {
            set_error(sa, call->args[2]->line, call->args[2]->column,
                      "map value has type %s, expected %s",
                      suru_type_to_string(vt),
                      suru_type_to_string(suru_type_value(mt)));
        }
        if (want_value) {
            set_error(sa, call->line, call->column,
                      "insert does not return a value");
            return TYPE_ERROR;
        }
        return TYPE_NOTHING;
    }

    /* replace / remove: list or map, disambiguated by first arg */
    if (strcmp(name, "replace") == 0 || strcmp(name, "remove") == 0) {
        int is_replace = (strcmp(name, "replace") == 0);
        int want_n = is_replace ? 3 : 2;
        if (n != want_n) {
            set_error(sa, call->line, call->column,
                      "%s expects %d arguments, got %d", name, want_n, n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType ct = type_arg(sa, call, 0);
        SuruType it = type_arg(sa, call, 1);
        SuruType vt = (n == 3) ? type_arg(sa, call, 2) : TYPE_NONE;
        if (ct == TYPE_ERROR || it == TYPE_ERROR ||
            (n == 3 && vt == TYPE_ERROR)) return TYPE_ERROR;

        if (suru_type_is_list(ct)) {
            if (!is_mutable_target(sa, call->args[0], name)) return TYPE_ERROR;
            if (it != TYPE_INT) {
                set_error(sa, call->args[1]->line, call->args[1]->column,
                          "list index must be Int (got %s)",
                          suru_type_to_string(it));
            }
            if (is_replace && vt != suru_type_element(ct)) {
                set_error(sa, call->args[2]->line, call->args[2]->column,
                          "list element has type %s, expected %s",
                          suru_type_to_string(vt),
                          suru_type_to_string(suru_type_element(ct)));
            }
        } else if (suru_type_is_map(ct)) {
            if (!is_mutable_target(sa, call->args[0], name)) return TYPE_ERROR;
            if (it != suru_type_key(ct)) {
                set_error(sa, call->args[1]->line, call->args[1]->column,
                          "map key has type %s, expected %s",
                          suru_type_to_string(it),
                          suru_type_to_string(suru_type_key(ct)));
            }
            if (is_replace && vt != suru_type_value(ct)) {
                set_error(sa, call->args[2]->line, call->args[2]->column,
                          "map value has type %s, expected %s",
                          suru_type_to_string(vt),
                          suru_type_to_string(suru_type_value(ct)));
            }
        } else {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "%s requires a List or Map as its first argument (got %s)",
                      name, suru_type_to_string(ct));
            return TYPE_ERROR;
        }
        if (want_value) {
            set_error(sa, call->line, call->column,
                      "%s does not return a value", name);
            return TYPE_ERROR;
        }
        return TYPE_NOTHING;
    }

    /* argument_count: () -> Int (number of user arguments) */
    if (strcmp(name, "argument_count") == 0) {
        if (n != 0) {
            set_error(sa, call->line, call->column,
                      "argument_count expects no arguments, got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        return want_value ? TYPE_INT : TYPE_NOTHING;
    }

    /* argument: Int index -> Text */
    if (strcmp(name, "argument") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "argument expects 1 argument (an index), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType it = type_arg(sa, call, 0);
        if (it == TYPE_ERROR) return TYPE_ERROR;
        if (it != TYPE_INT) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "argument index must be Int (got %s)",
                      suru_type_to_string(it));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_TEXT : TYPE_NOTHING;
    }

    /* fail_with: Int code, Text message -> Nothing (statement only) */
    if (strcmp(name, "fail_with") == 0) {
        if (n != 2) {
            set_error(sa, call->line, call->column,
                      "fail_with expects 2 arguments (a code and a message), "
                      "got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType ct = type_arg(sa, call, 0);
        SuruType mt = type_arg(sa, call, 1);
        if (ct == TYPE_ERROR || mt == TYPE_ERROR) return TYPE_ERROR;
        if (ct != TYPE_INT) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "fail_with code must be Int (got %s)",
                      suru_type_to_string(ct));
            return TYPE_ERROR;
        }
        if (suru_type_kind(mt) != SURU_TYPE_TEXT) {
            set_error(sa, call->args[1]->line, call->args[1]->column,
                      "fail_with message must be Text (got %s)",
                      suru_type_to_string(mt));
            return TYPE_ERROR;
        }
        if (want_value) {
            set_error(sa, call->line, call->column,
                      "fail_with does not return a value");
            return TYPE_ERROR;
        }
        return TYPE_NOTHING;
    }

    /* file_exists: Text path -> Bool */
    if (strcmp(name, "file_exists") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "file_exists expects 1 argument (a path), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType pt = type_arg(sa, call, 0);
        if (pt == TYPE_ERROR) return TYPE_ERROR;
        if (suru_type_kind(pt) != SURU_TYPE_TEXT) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "file_exists requires a Text path (got %s)",
                      suru_type_to_string(pt));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_BOOL : TYPE_NOTHING;
    }

    /* char_code: Text -> Int (code point of the first character; -1 empty) */
    if (strcmp(name, "char_code") == 0) {
        if (n != 1) {
            set_error(sa, call->line, call->column,
                      "char_code expects 1 argument (a Text), got %d", n);
            for (int i = 0; i < n; i++) (void)type_arg(sa, call, i);
            return TYPE_ERROR;
        }
        SuruType ct = type_arg(sa, call, 0);
        if (ct == TYPE_ERROR) return TYPE_ERROR;
        if (suru_type_kind(ct) != SURU_TYPE_TEXT) {
            set_error(sa, call->args[0]->line, call->args[0]->column,
                      "char_code requires a Text argument (got %s)",
                      suru_type_to_string(ct));
            return TYPE_ERROR;
        }
        return want_value ? TYPE_INT : TYPE_NOTHING;
    }

    return TYPE_NONE; /* not a builtin */
}

static SuruType type_of_call(SemAnalyzer *sa, const AstNode *call, int want_value) {
    SuruType bt = type_of_builtin(sa, call, want_value);
    if (bt != TYPE_NONE) return bt;

    FnSig *sig = find_sig(sa->signatures, call->name);
    if (!sig) {
        set_error(sa, call->line, call->column,
                  "invoke of undefined function '%s'", call->name);
        for (int i = 0; i < call->n_args; i++) (void)type_of_expr(sa, call->args[i]);
        return TYPE_ERROR;
    }
    if (call->n_args != sig->n_params) {
        set_error(sa, call->line, call->column,
                  "function '%s' expects %d argument(s), got %d",
                  call->name, sig->n_params, call->n_args);
        for (int i = 0; i < call->n_args; i++) (void)type_of_expr(sa, call->args[i]);
        return TYPE_ERROR;
    }
    for (int i = 0; i < call->n_args; i++) {
        SuruType at = type_of_expr(sa, call->args[i]);
        if (at == TYPE_ERROR) continue;
        if (at == TYPE_NOTHING) {
            set_error(sa, call->args[i]->line, call->args[i]->column,
                      "argument %d of '%s' has type Nothing",
                      i + 1, call->name);
            continue;
        }
        if (at != sig->param_types[i]) {
            set_error(sa, call->args[i]->line, call->args[i]->column,
                      "argument %d of '%s' has type %s, expected %s",
                      i + 1, call->name,
                      suru_type_to_string(at),
                      suru_type_to_string(sig->param_types[i]));
        }
    }
    if (want_value) {
        if (sig->ret_type == TYPE_NOTHING) {
            set_error(sa, call->line, call->column,
                      "function '%s' returns Nothing and cannot be used as a value",
                      call->name);
            return TYPE_ERROR;
        }
        return sig->ret_type;
    }
    return TYPE_NOTHING;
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
            sem_ref_add(sa, expr, sym);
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

        case AST_CALL_EXPR:
            return type_of_call(sa, expr, 1);

        case AST_LIST_LIT: {
            if (expr->n_args == 0) {
                set_error(sa, expr->line, expr->column,
                          "cannot infer element type of empty list literal");
                return TYPE_ERROR;
            }
            SuruType elem = TYPE_ERROR;
            for (int i = 0; i < expr->n_args; i++) {
                SuruType t = type_of_expr(sa, expr->args[i]);
                if (t == TYPE_ERROR) { elem = TYPE_ERROR; continue; }
                if (t == TYPE_NOTHING) {
                    set_error(sa, expr->args[i]->line, expr->args[i]->column,
                              "list elements cannot have type Nothing");
                    elem = TYPE_ERROR;
                    continue;
                }
                if (i == 0) {
                    elem = t;
                } else if (elem != TYPE_ERROR && t != elem) {
                    set_error(sa, expr->line, expr->column,
                              "list elements must all have the same type "
                              "(found %s and %s)",
                              suru_type_to_string(elem),
                              suru_type_to_string(t));
                    elem = TYPE_ERROR;
                }
            }
            if (elem == TYPE_ERROR) return TYPE_ERROR;
            return suru_type_list(elem);
        }

        case AST_SET_LIT: {
            if (expr->n_args == 0) {
                set_error(sa, expr->line, expr->column,
                          "cannot infer element type of empty set literal");
                return TYPE_ERROR;
            }
            SuruType elem = TYPE_ERROR;
            for (int i = 0; i < expr->n_args; i++) {
                SuruType t = type_of_expr(sa, expr->args[i]);
                if (t == TYPE_ERROR) { elem = TYPE_ERROR; continue; }
                if (t == TYPE_NOTHING) {
                    set_error(sa, expr->args[i]->line, expr->args[i]->column,
                              "set elements cannot have type Nothing");
                    elem = TYPE_ERROR;
                    continue;
                }
                if (i == 0) {
                    elem = t;
                } else if (elem != TYPE_ERROR && t != elem) {
                    set_error(sa, expr->line, expr->column,
                              "set elements must all have the same type "
                              "(found %s and %s)",
                              suru_type_to_string(elem),
                              suru_type_to_string(t));
                    elem = TYPE_ERROR;
                }
            }
            if (elem == TYPE_ERROR) return TYPE_ERROR;
            return suru_type_set(elem);
        }

        case AST_MAP_LIT: {
            if (expr->n_args == 0) {
                set_error(sa, expr->line, expr->column,
                          "cannot infer key/value type of empty map literal");
                return TYPE_ERROR;
            }
            SuruType kt = TYPE_ERROR, vt = TYPE_ERROR;
            for (int i = 0; i < expr->n_args; i++) {
                AstNode *entry = expr->args[i];
                if (entry->kind != AST_MAP_ENTRY) {
                    set_error(sa, entry->line, entry->column,
                              "malformed map entry");
                    return TYPE_ERROR;
                }
                SuruType k = type_of_expr(sa, entry->lhs);
                SuruType v = type_of_expr(sa, entry->rhs);
                if (k == TYPE_ERROR || v == TYPE_ERROR) {
                    kt = vt = TYPE_ERROR;
                    continue;
                }
                if (k == TYPE_NOTHING || v == TYPE_NOTHING) {
                    set_error(sa, entry->line, entry->column,
                              "map keys and values cannot be Nothing");
                    kt = vt = TYPE_ERROR;
                    continue;
                }
                if (i == 0) {
                    kt = k;
                    vt = v;
                } else {
                    if (kt != TYPE_ERROR && k != kt) {
                        set_error(sa, entry->line, entry->column,
                                  "map keys must all have the same type "
                                  "(found %s and %s)",
                                  suru_type_to_string(kt),
                                  suru_type_to_string(k));
                        kt = TYPE_ERROR;
                    }
                    if (vt != TYPE_ERROR && v != vt) {
                        set_error(sa, entry->line, entry->column,
                                  "map values must all have the same type "
                                  "(found %s and %s)",
                                  suru_type_to_string(vt),
                                  suru_type_to_string(v));
                        vt = TYPE_ERROR;
                    }
                }
            }
            if (kt == TYPE_ERROR || vt == TYPE_ERROR) return TYPE_ERROR;
            return suru_type_map(kt, vt);
        }

        case AST_EMPTY_COLLECTION:
            return expr->collection_type;

        case AST_LIST_INDEX: {
            SuruType lt = type_of_expr(sa, expr->lhs);
            SuruType it = type_of_expr(sa, expr->rhs);
            if (lt == TYPE_ERROR || it == TYPE_ERROR) return TYPE_ERROR;
            if (!suru_type_is_list(lt)) {
                set_error(sa, expr->lhs->line, expr->lhs->column,
                          "indexing with 'at' requires a List (got %s)",
                          suru_type_to_string(lt));
                return TYPE_ERROR;
            }
            if (it != TYPE_INT) {
                set_error(sa, expr->rhs->line, expr->rhs->column,
                          "list index must be Int (got %s)",
                          suru_type_to_string(it));
                return TYPE_ERROR;
            }
            return suru_type_element(lt);
        }

        default:
            set_error(sa, expr->line, expr->column,
                      "unsupported expression");
            return TYPE_ERROR;
    }
}

/* ------------------------------------------------------------------ */
/*  Statement checking                                                  */
/* ------------------------------------------------------------------ */
static void check_stmts(SemAnalyzer *sa, AstNode **stmts, int n);
static int stmt_guarantees_return(SemAnalyzer *sa, const AstNode *stmt);
static int is_guaranteed_return_list(SemAnalyzer *sa, AstNode **stmts, int n);

/* Does this statement list end with an unconditional return path?
 * Only the LAST statement matters when it is a guarantee form;
 * earlier guaranteed returns make the whole list guaranteed too
 * (e.g. give is unconditional). */
static int is_guaranteed_return_list(SemAnalyzer *sa, AstNode **stmts, int n) {
    for (int i = 0; i < n; i++) {
        if (stmt_guarantees_return(sa, stmts[i])) return 1;
    }
    return 0;
}

/* A statement guarantees a return if:
 *  - it is `give ...` (any form; validators handle type agreement), or
 *  - it is a `choose` where every arm (including otherwise) guarantees, or
 *  - it is a block whose statements guarantee (handled by list helper).
 * Loops never guarantee (may exit without returning). */
static int stmt_guarantees_return(SemAnalyzer *sa, const AstNode *stmt) {
    (void)sa;
    switch (stmt->kind) {
        case AST_GIVE:
            return 1;
        case AST_CHOOSE: {
            int has_otherwise = 0;
            for (int i = 0; i < stmt->n_arms; i++) {
                AstNode *arm = stmt->arms[i];
                if (arm->kind == AST_OTHERWISE_ARM) has_otherwise = 1;
                if (!is_guaranteed_return_list(sa, arm->body, arm->n_body)) {
                    return 0;
                }
            }
            return has_otherwise;
        }
        default:
            return 0;
    }
}

static void check_arm(SemAnalyzer *sa, const AstNode *arm) {
    Scope *saved = sa->scope;
    sa->scope = scope_new(saved);
    char suffix[64];
    snprintf(suffix, sizeof(suffix), "when%d:%d", arm->line, arm->column);
    scope_set_path(sa->scope, suffix);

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
            SuruType t = type_of_expr(sa, stmt->init);
            if (scope_declares_here(sa->scope, stmt->name)) {
                set_error(sa, stmt->line, stmt->column,
                          "variable '%s' is already declared in this scope",
                          stmt->name);
                return;
            }
            int is_glob = (sa->scope == sa->global_scope) ? 1 : 0;
            scope_add(sa->scope, stmt->name, stmt->mutable_, is_glob, t);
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
            SuruType t = type_of_expr(sa, stmt->expr);
            if (t == TYPE_NOTHING) {
                set_error(sa, stmt->line, stmt->column,
                          "'show' cannot display a Nothing value");
            }
            break;
        }
        case AST_INVOKE: {
            (void)type_of_call(sa, stmt, 0);
            break;
        }
        case AST_GIVE: {
            if (!sa->in_function) {
                set_error(sa, stmt->line, stmt->column,
                          "'give' outside a function is invalid");
                break;
            }
            if (sa->cur_ret == TYPE_NOTHING) {
                if (stmt->expr) {
                    (void)type_of_expr(sa, stmt->expr);
                    set_error(sa, stmt->line, stmt->column,
                              "cannot return a value from a Nothing function");
                }
            } else {
                if (!stmt->expr) {
                    set_error(sa, stmt->line, stmt->column,
                              "bare 'give' is invalid in a function that "
                              "returns %s", suru_type_to_string(sa->cur_ret));
                } else {
                    SuruType t = type_of_expr(sa, stmt->expr);
                    if (t != TYPE_ERROR && t != sa->cur_ret) {
                        set_error(sa, stmt->line, stmt->column,
                                  "return type mismatch (expected %s, got %s)",
                                  suru_type_to_string(sa->cur_ret),
                                  suru_type_to_string(t));
                    }
                }
            }
            break;
        }
        case AST_CHOOSE: {
            for (int i = 0; i < stmt->n_arms; i++) {
                check_arm(sa, stmt->arms[i]);
            }
            break;
        }
        case AST_EACH: {
            SuruType ct = type_of_expr(sa, stmt->expr);
            int is_text = suru_type_kind(ct) == SURU_TYPE_TEXT;
            int iterable = suru_type_is_list(ct) || suru_type_is_set(ct) ||
                           suru_type_is_map(ct) || is_text;
            if (ct != TYPE_ERROR && !iterable) {
                set_error(sa, stmt->expr->line, stmt->expr->column,
                          "'repeat each' requires a List, Map, Set, or Text (got %s)",
                          suru_type_to_string(ct));
            }
            Scope *saved = sa->scope;
            sa->scope = scope_new(saved);
            char suffix[64];
            snprintf(suffix, sizeof(suffix), "each%d:%d", stmt->line, stmt->column);
            scope_set_path(sa->scope, suffix);
            if (ct != TYPE_ERROR && iterable) {
                SuruType elem = is_text
                                    ? TYPE_TEXT
                                    : (suru_type_is_map(ct) ? suru_type_key(ct)
                                                            : suru_type_element(ct));
                scope_add(sa->scope, stmt->name, 0, 0, elem);
            } else {
                scope_add(sa->scope, stmt->name, 0, 0, TYPE_ERROR);
            }
            sa->loop_depth++;
            check_stmts(sa, stmt->body, stmt->n_body);
            sa->loop_depth--;
            Scope *top = sa->scope;
            sa->scope = top->parent;
            top->parent = NULL;
            scope_free(top);
            break;
        }
        case AST_REPEAT: {
            SuruType ct = type_of_expr(sa, stmt->cond);
            if (ct != TYPE_BOOL && ct != TYPE_ERROR) {
                set_error(sa, stmt->cond->line, stmt->cond->column,
                          "'repeat while' condition must be Bool (got %s)",
                          suru_type_to_string(ct));
            }
            Scope *saved = sa->scope;
            sa->scope = scope_new(saved);
            char suffix[64];
            snprintf(suffix, sizeof(suffix), "repeat%d:%d", stmt->line, stmt->column);
            scope_set_path(sa->scope, suffix);
            sa->loop_depth++;
            check_stmts(sa, stmt->body, stmt->n_body);
            sa->loop_depth--;
            Scope *top = sa->scope;
            sa->scope = top->parent;
            top->parent = NULL;
            scope_free(top);
            break;
        }
        case AST_LEAVE: {
            if (sa->loop_depth == 0) {
                set_error(sa, stmt->line, stmt->column,
                          "'leave repeat' outside a loop is invalid");
            }
            break;
        }
        case AST_SKIP: {
            if (sa->loop_depth == 0) {
                set_error(sa, stmt->line, stmt->column,
                          "'skip repeat' outside a loop is invalid");
            }
            break;
        }
        default:
            set_error(sa, stmt->line, stmt->column,
                      "unsupported statement");
            break;
    }
}

static void check_stmts(SemAnalyzer *sa, AstNode **stmts, int n) {
    for (int i = 0; i < n; i++) {
        check_stmt(sa, stmts[i]);
    }
}

/* ------------------------------------------------------------------ */
/*  Top-level driver                                                    */
/* ------------------------------------------------------------------ */
int sem_analyze(SemAnalyzer *sa, const AstNode *program) {
    if (!program || program->kind != AST_PROGRAM) {
        set_error(sa, 0, 0, "internal error: not a program");
        return 0;
    }

    /* Hoist function signatures first (forward calls + recursion). */
    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn = program->functions[i];
        if (find_sig(sa->signatures, fn->name)) {
            set_error(sa, fn->line, fn->column,
                      "duplicate function '%s'", fn->name);
            continue;
        }

        /* Validate parameter names are unique. */
        int dup = 0;
        for (int a = 0; a < fn->n_params && !dup; a++) {
            for (int b = a + 1; b < fn->n_params; b++) {
                if (strcmp(fn->params[a]->name, fn->params[b]->name) == 0) {
                    set_error(sa, fn->params[b]->line, fn->params[b]->column,
                              "duplicate parameter name '%s' in function '%s'",
                              fn->params[b]->name, fn->name);
                    dup = 1;
                    break;
                }
            }
        }

        FnSig *sig = (FnSig *)calloc(1, sizeof(FnSig));
        sig->name = suru_strdup(fn->name);
        sig->ret_type = fn->ret_type;
        sig->n_params = fn->n_params;
        if (fn->n_params > 0) {
            sig->param_types = (SuruType *)malloc(
                (size_t)fn->n_params * sizeof(SuruType));
            for (int p = 0; p < fn->n_params; p++) {
                sig->param_types[p] = fn->params[p]->param_type;
            }
        }
        sig->next = sa->signatures;
        sa->signatures = sig;
    }

    /* Hoist top-level variable declarations into the global scope so
     * function bodies can reference globals declared later in the file.
     * Initializer types are computed by typing the initializer expression
     * in the global scope (earlier globals already visible). */
    for (int i = 0; i < program->n_body; i++) {
        AstNode *stmt = program->body[i];
        if (stmt->kind == AST_VAR_DECL) {
            if (scope_declares_here(sa->global_scope, stmt->name)) {
                set_error(sa, stmt->line, stmt->column,
                          "variable '%s' is already declared in this scope",
                          stmt->name);
                continue;
            }
            /* Type the initializer with globals-so-far visible. */
            Scope *saved = sa->scope;
            sa->scope = sa->global_scope;
            sa->record_refs = 0;
            SuruType t = type_of_expr(sa, stmt->init);
            sa->record_refs = 1;
            sa->scope = saved;
            scope_add(sa->global_scope, stmt->name, stmt->mutable_, 1, t);
        }
    }

    /* Check each function body (global scope is the parent scope). */
    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn = program->functions[i];
        sa->in_function = 1;
        sa->in_top_level = 0;
        sa->loop_depth = 0;
        sa->cur_ret = fn->ret_type;

        Scope *saved = sa->scope;
        sa->scope = scope_new(sa->global_scope);
        char fn_suffix[256];
        snprintf(fn_suffix, sizeof(fn_suffix), "f.%s", fn->name);
        scope_set_path(sa->scope, fn_suffix);

        /* Parameters are immutable bindings. */
        for (int p = 0; p < fn->n_params; p++) {
            scope_add(sa->scope, fn->params[p]->name, 0, 0,
                      fn->params[p]->param_type);
        }

        check_stmts(sa, fn->body, fn->n_body);

        if (fn->ret_type != TYPE_NOTHING &&
            fn->ret_type != TYPE_ERROR &&
            !is_guaranteed_return_list(sa, fn->body, fn->n_body)) {
            set_error(sa, fn->line, fn->column,
                      "function '%s' may finish without returning a %s",
                      fn->name, suru_type_to_string(fn->ret_type));
        }

        Scope *top = sa->scope;
        sa->scope = top->parent;
        top->parent = NULL;
        scope_free(top);
        sa->scope = saved;
        sa->in_function = 0;
        sa->cur_ret = TYPE_NOTHING;
    }

    /* Check top-level statements against the global scope, in order.
     * VAR_DECLs were already hoisted above; their statement pass re-types
     * the initializer for diagnostics but must not redeclare. */
    sa->in_top_level = 1;
    sa->in_function = 0;
    sa->cur_ret = TYPE_NOTHING;
    sa->loop_depth = 0;
    sa->scope = sa->global_scope;
    for (int i = 0; i < program->n_body; i++) {
        AstNode *stmt = program->body[i];
        if (stmt->kind == AST_VAR_DECL) {
            /* initializers were typed during hoisting; re-check for
             * diagnostics but skip the redeclaration error by checking
             * only the expression (which is also the hoisted behavior). */
            (void)type_of_expr(sa, stmt->init);
            continue;
        }
        check_stmt(sa, stmt);
    }
    sa->in_top_level = 0;

    return sa->n_errors == 0;
}
