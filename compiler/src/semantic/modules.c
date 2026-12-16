#include "suru/modules.h"
#include "suru/parser.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/*  Module record                                                       */
/* ------------------------------------------------------------------ */
typedef struct Module {
    char *stem;          /* language-level module name (file stem)     */
    char *path;          /* resolved filesystem path                   */
    AstNode *program;    /* parsed AST (owned)                         */
    int visiting;        /* 1 = on the import stack                    */
    char **decls;        /* top-level declared names (original)         */
    int n_decls;
    char **exports;      /* shared top-level names (original)           */
    int n_exports;
    char **imports;      /* imported module stems                     */
    int n_imports;
    int is_entry;        /* 1 for the module named on the command line */
} Module;

typedef struct Loader {
    Module **order;       /* post-order: dependencies before importers */
    int n_order;
    int cap_order;
    char *error;
} Loader;

typedef struct LocalNames {
    char **names;
    int n;
    int cap;
} LocalNames;

typedef struct Rewriter {
    Loader *ld;
    Module *mod;
    LocalNames locals;
} Rewriter;

/* ------------------------------------------------------------------ */
/*  Basic helpers                                                       */
/* ------------------------------------------------------------------ */
static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *out = (char *)malloc(n);
    if (out) memcpy(out, s, n);
    return out;
}

static void loader_error(Loader *ld, const char *fmt, ...) {
    if (ld->error) return;
    char detail[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(detail, sizeof(detail), fmt, args);
    va_end(args);
    size_t n = strlen(detail) + 1;
    ld->error = (char *)malloc(n);
    if (ld->error) memcpy(ld->error, detail, n);
}

static char *stem_of(const char *path) {
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    size_t len = strlen(base);
    if (len > 5 && strcmp(base + len - 5, ".suru") == 0) len -= 5;
    char *out = (char *)malloc(len + 1);
    if (out) {
        memcpy(out, base, len);
        out[len] = '\0';
    }
    return out;
}

static char *dir_of(const char *path) {
    const char *slash = strrchr(path, '/');
    if (!slash) return xstrdup("");
    size_t len = (size_t)(slash - path) + 1;
    char *out = (char *)malloc(len + 1);
    if (out) {
        memcpy(out, path, len);
        out[len] = '\0';
    }
    return out;
}

static Module *find_module(Loader *ld, const char *stem) {
    for (int i = 0; i < ld->n_order; i++) {
        if (strcmp(ld->order[i]->stem, stem) == 0) return ld->order[i];
    }
    return NULL;
}

static int name_in(char **names, int n, const char *name) {
    for (int i = 0; i < n; i++) {
        if (strcmp(names[i], name) == 0) return 1;
    }
    return 0;
}

static void name_push(char ***names, int *n, char *name) {
    *names = (char **)realloc(*names, (size_t)(*n + 1) * sizeof(char *));
    (*names)[(*n)++] = name;
}

/* ------------------------------------------------------------------ */
/*  Locals stack for scope-aware rewriting                              */
/* ------------------------------------------------------------------ */
static void locals_add(Rewriter *rw, const char *name) {
    if (!name) return;
    LocalNames *ln = &rw->locals;
    if (ln->n == ln->cap) {
        ln->cap = ln->cap ? ln->cap * 2 : 8;
        ln->names = (char **)realloc(ln->names,
                                     (size_t)ln->cap * sizeof(char *));
    }
    ln->names[ln->n++] = xstrdup(name);
}

static int locals_has(const Rewriter *rw, const char *name) {
    for (int i = rw->locals.n - 1; i >= 0; i--) {
        if (strcmp(rw->locals.names[i], name) == 0) return 1;
    }
    return 0;
}

static int locals_mark(const Rewriter *rw) { return rw->locals.n; }

static void locals_release_to(Rewriter *rw, int mark) {
    while (rw->locals.n > mark) {
        free(rw->locals.names[--rw->locals.n]);
    }
}

/* ------------------------------------------------------------------ */
/*  Reference classification and rewriting                              */
/* ------------------------------------------------------------------ */
static const char *text_after_dot(const char *s) {
    const char *dot = strchr(s, '.');
    return dot ? dot + 1 : NULL;
}

/* Validate a dotted reference `stem.name` from module `from`. Returns the
 * unchanged name when valid, NULL on error. */
static char *check_dotted(Loader *ld, Module *from, char *name,
                          int line, int column) {
    const char *rest = text_after_dot(name);
    if (!rest) return name;
    size_t stem_len = (size_t)(rest - 1 - name);
    char *stem = (char *)malloc(stem_len + 1);
    if (!stem) return name;
    memcpy(stem, name, stem_len);
    stem[stem_len] = '\0';
    Module *target = find_module(ld, stem);
    if (!target) {
        loader_error(ld, "%s:%d:%d: error: unknown module '%s'",
                     from->path, line, column, stem);
        free(stem);
        return NULL;
    }
    if (!name_in(from->imports, from->n_imports, stem)) {
        loader_error(ld,
                     "%s:%d:%d: error: module '%s' is not imported (add 'use %s')",
                     from->path, line, column, stem, stem);
        free(stem);
        return NULL;
    }
    if (!name_in(target->exports, target->n_exports, rest)) {
        loader_error(ld,
                     "%s:%d:%d: error: '%s' is not shared by module '%s'",
                     from->path, line, column, rest, stem);
        free(stem);
        return NULL;
    }
    free(stem);
    return name;
}

/* Qualify an unqualified name according to the current module and local
 * scope. Returns the maybe-new owned name, or NULL on error. */
static char *resolve_ref(Loader *ld, Module *mod, Rewriter *rw, char *name,
                         int line, int column) {
    if (!name || name[0] == '\0') return name;
    if (strchr(name, '.')) {
        return check_dotted(ld, mod, name, line, column);
    }
    if (rw && locals_has(rw, name)) return name;
    /* Reference to a declaration in the same (non-entry) module: it was
     * qualified at declaration time. */
    if (!mod->is_entry && mod->stem &&
        name_in(mod->decls, mod->n_decls, name)) {
        size_t n = strlen(mod->stem) + 1 + strlen(name) + 1;
        char *q = (char *)malloc(n);
        if (!q) return name;
        snprintf(q, n, "%s.%s", mod->stem, name);
        free(name);
        return q;
    }
    /* Reference to an import of another module. */
    for (int i = 0; i < ld->n_order; i++) {
        Module *t = ld->order[i];
        if (t == mod) continue;
        if (name_in(mod->imports, mod->n_imports, t->stem) &&
            name_in(t->exports, t->n_exports, name)) {
            size_t n = strlen(t->stem) + 1 + strlen(name) + 1;
            char *q = (char *)malloc(n);
            if (!q) return name;
            snprintf(q, n, "%s.%s", t->stem, name);
            free(name);
            return q;
        }
    }
    return name;
}

static void rewrite_node(Rewriter *rw, AstNode *n);

static void rewrite_list(Rewriter *rw, AstNode **items, int count) {
    for (int i = 0; i < count; i++) rewrite_node(rw, items[i]);
}

static void rewrite_node(Rewriter *rw, AstNode *n) {
    if (!n) return;
    Loader *ld = rw->ld;
    Module *mod = rw->mod;

    switch (n->kind) {
        case AST_FUNC_DECL: {
            int mark = locals_mark(rw);
            for (int i = 0; i < n->n_params; i++) {
                locals_add(rw, n->params[i]->name);
                rewrite_node(rw, n->params[i]);
            }
            rewrite_list(rw, n->body, n->n_body);
            locals_release_to(rw, mark);
            break;
        }
        case AST_VAR_DECL:
            rewrite_node(rw, n->init);
            if (mod->stem) locals_add(rw, n->name);
            break;
        case AST_ASSIGN:
            n->target = resolve_ref(ld, mod, rw, n->target, n->line, n->column);
            rewrite_node(rw, n->expr);
            break;
        case AST_IDENT:
            n->ident_name = resolve_ref(ld, mod, rw, n->ident_name,
                                        n->line, n->column);
            break;
        case AST_INVOKE:
        case AST_CALL_EXPR:
            n->name = resolve_ref(ld, mod, rw, n->name, n->line, n->column);
            rewrite_list(rw, n->args, n->n_args);
            break;
        case AST_EACH: {
            rewrite_node(rw, n->expr);
            int mark = locals_mark(rw);
            locals_add(rw, n->name);
            rewrite_list(rw, n->body, n->n_body);
            locals_release_to(rw, mark);
            break;
        }
        case AST_REPEAT:
            rewrite_node(rw, n->cond);
            {
                int mark = locals_mark(rw);
                rewrite_list(rw, n->body, n->n_body);
                locals_release_to(rw, mark);
            }
            break;
        case AST_CHOOSE:
            for (int i = 0; i < n->n_arms; i++) {
                AstNode *arm = n->arms[i];
                if (arm->cond) rewrite_node(rw, arm->cond);
                int mark = locals_mark(rw);
                rewrite_list(rw, arm->body, arm->n_body);
                locals_release_to(rw, mark);
            }
            break;
        default:
            if (n->init) rewrite_node(rw, n->init);
            if (n->expr) rewrite_node(rw, n->expr);
            if (n->cond) rewrite_node(rw, n->cond);
            if (n->lhs) rewrite_node(rw, n->lhs);
            if (n->rhs) rewrite_node(rw, n->rhs);
            if (n->operand) rewrite_node(rw, n->operand);
            rewrite_list(rw, n->args, n->n_args);
            rewrite_list(rw, n->body, n->n_body);
            rewrite_list(rw, n->arms, n->n_arms);
            break;
    }
}

/* ------------------------------------------------------------------ */
/*  Loading                                                             */
/* ------------------------------------------------------------------ */
static Module *load_module(Loader *ld, const char *stem, const char *dir,
                           const char *from_file, int from_line, int from_col,
                           int depth, int entry_path_exact) {
    if (depth > 64) {
        loader_error(ld, "%s:%d:%d: error: module import chain too deep",
                     from_file, from_line, from_col);
        return NULL;
    }
    Module *existing = find_module(ld, stem);
    if (existing) {
        if (existing->visiting) {
            loader_error(ld,
                "%s:%d:%d: error: circular module import involving '%s'",
                from_file, from_line, from_col, stem);
            return NULL;
        }
        return existing;
    }

    char *path;
    if (entry_path_exact) {
        path = xstrdup(from_file);
    } else {
        size_t n = strlen(dir) + strlen(stem) + 6;
        path = (char *)malloc(n);
        if (!path) return NULL;
        snprintf(path, n, "%s%s.suru", dir, stem);
    }

    Module *m = (Module *)calloc(1, sizeof(Module));
    m->stem = xstrdup(stem);
    m->path = xstrdup(path);
    m->visiting = 1;
    /* Register before recursing so cycles resolve to this record. */
    if (ld->n_order == ld->cap_order) {
        ld->cap_order = ld->cap_order ? ld->cap_order * 2 : 8;
        ld->order = (Module **)realloc(ld->order,
            (size_t)ld->cap_order * sizeof(Module *));
    }
    int own_index = ld->n_order;
    ld->order[ld->n_order++] = m;

    Parser *p = parser_open(path);
    if (!p) {
        loader_error(ld, "%s:%d:%d: error: cannot open module '%s' at '%s'",
                     from_file, from_line, from_col, stem, path);
        free(path);
        return NULL;
    }
    AstNode *program = parser_parse_program(p);
    if (!program) {
        loader_error(ld, "%s:%d:%d: error: %s", path,
                     parser_error_line(p), parser_error_column(p),
                     parser_error(p));
        parser_close(p);
        free(path);
        return NULL;
    }
    parser_close(p);
    m->program = program;

    char *child_dir = dir_of(path);
    int mark_imports = 0;
    (void)mark_imports;
    for (int i = 0; i < program->n_uses; i++) {
        AstNode *use = program->uses[i];
        if (name_in(m->imports, m->n_imports, use->name)) {
            loader_error(ld, "%s:%d:%d: error: duplicate import of '%s'",
                         path, use->line, use->column, use->name);
            free(child_dir);
            free(path);
            return NULL;
        }
        name_push(&m->imports, &m->n_imports, xstrdup(use->name));
        Module *dep = load_module(ld, use->name, child_dir, path, use->line,
                                  use->column, depth + 1, 0);
        if (!dep) {
            free(child_dir);
            free(path);
            return NULL;
        }
        (void)dep;
    }
    free(child_dir);
    free(path);
    m->visiting = 0;

    /* Reorder so this module comes after its dependencies: move it to the
     * end of the order array (leaving dependencies in front). */
    if (own_index != ld->n_order - 1) {
        Module *self = ld->order[own_index];
        memmove(&ld->order[own_index], &ld->order[own_index + 1],
                (size_t)(ld->n_order - own_index - 1) * sizeof(Module *));
        ld->order[ld->n_order - 1] = self;
    }
    return m;
}

/* ------------------------------------------------------------------ */
/*  Entry point                                                        */
/* ------------------------------------------------------------------ */
AstNode *modules_load_program(const char *entry_path, char **first_error) {
    Loader ld;
    memset(&ld, 0, sizeof(ld));
    *first_error = NULL;

    char *stem = stem_of(entry_path);
    char *dir = dir_of(entry_path);
    Module *entry = load_module(&ld, stem, dir, entry_path, 1, 1, 0, 1);
    free(stem);
    free(dir);
    if (entry) entry->is_entry = 1;
    if (!entry) {
        *first_error = ld.error ? ld.error : xstrdup("module loading failed");
        for (int i = 0; i < ld.n_order; i++) {
            Module *m = ld.order[i];
            ast_free(m->program);
            free(m->stem); free(m->path);
            for (int j = 0; j < m->n_decls; j++) free(m->decls[j]);
            free(m->decls);
            for (int j = 0; j < m->n_exports; j++) free(m->exports[j]);
            free(m->exports);
            for (int j = 0; j < m->n_imports; j++) free(m->imports[j]);
            free(m->imports);
            free(m);
        }
        free(ld.order);
        return NULL;
    }

    /* Collect declarations/exports for every module. */
    for (int i = 0; i < ld.n_order; i++) {
        Module *m = ld.order[i];
        for (int j = 0; j < m->program->n_functions; j++) {
            AstNode *fn = m->program->functions[j];
            name_push(&m->decls, &m->n_decls, xstrdup(fn->name));
            if (fn->shared_) {
                name_push(&m->exports, &m->n_exports, xstrdup(fn->name));
            }
        }
        for (int j = 0; j < m->program->n_body; j++) {
            AstNode *st = m->program->body[j];
            if (st->kind == AST_VAR_DECL) {
                name_push(&m->decls, &m->n_decls, xstrdup(st->name));
                if (st->shared_) {
                    name_push(&m->exports, &m->n_exports, xstrdup(st->name));
                }
            }
        }
    }

    /* Rename non-entry module declarations, then rewrite references. */
    for (int i = 0; i < ld.n_order; i++) {
        Module *m = ld.order[i];
        if (m == entry) continue;
        for (int j = 0; j < m->program->n_functions; j++) {
            AstNode *fn = m->program->functions[j];
            size_t n = strlen(m->stem) + 1 + strlen(fn->name) + 1;
            char *q = (char *)malloc(n);
            snprintf(q, n, "%s.%s", m->stem, fn->name);
            free(fn->name);
            fn->name = q;
        }
        for (int j = 0; j < m->program->n_body; j++) {
            AstNode *st = m->program->body[j];
            if (st->kind != AST_VAR_DECL) continue;
            size_t n = strlen(m->stem) + 1 + strlen(st->name) + 1;
            char *q = (char *)malloc(n);
            snprintf(q, n, "%s.%s", m->stem, st->name);
            free(st->name);
            st->name = q;
        }
    }
    for (int i = 0; i < ld.n_order; i++) {
        Module *m = ld.order[i];
        Rewriter rw;
        memset(&rw, 0, sizeof(rw));
        rw.ld = &ld;
        rw.mod = m;
        /* Entry keeps its own names; only dotted references are checked.
         * Other modules rewrite their own declarations fully. */
        for (int j = 0; j < m->program->n_functions; j++)
            rewrite_node(&rw, m->program->functions[j]);
        for (int j = 0; j < m->program->n_body; j++)
            rewrite_node(&rw, m->program->body[j]);
        locals_release_to(&rw, 0);
        free(rw.locals.names);
        if (ld.error) break;
    }

    if (ld.error) {
        *first_error = ld.error;
        for (int i = 0; i < ld.n_order; i++) {
            Module *m = ld.order[i];
            ast_free(m->program);
            free(m->stem); free(m->path);
            for (int j = 0; j < m->n_decls; j++) free(m->decls[j]);
            free(m->decls);
            for (int j = 0; j < m->n_exports; j++) free(m->exports[j]);
            free(m->exports);
            for (int j = 0; j < m->n_imports; j++) free(m->imports[j]);
            free(m->imports);
            free(m);
        }
        free(ld.order);
        return NULL;
    }

    /* Merge: dependency modules first, then the entry module. */
    AstNode *merged = ast_program_new();
    for (int i = 0; i < ld.n_order; i++) {
        Module *m = ld.order[i];
        for (int j = 0; j < m->program->n_functions; j++)
            ast_add_function(merged, m->program->functions[j]);
        for (int j = 0; j < m->program->n_body; j++)
            ast_add_top_stmt(merged, m->program->body[j]);
        m->program->n_functions = 0;
        m->program->n_body = 0;
    }
    for (int i = 0; i < ld.n_order; i++) {
        Module *m = ld.order[i];
        ast_free(m->program);
        free(m->stem); free(m->path);
        for (int j = 0; j < m->n_decls; j++) free(m->decls[j]);
        free(m->decls);
        for (int j = 0; j < m->n_exports; j++) free(m->exports[j]);
        free(m->exports);
        for (int j = 0; j < m->n_imports; j++) free(m->imports[j]);
        free(m->imports);
        free(m);
    }
    free(ld.order);
    return merged;
}

void modules_error_free(char *error) {
    free(error);
}
