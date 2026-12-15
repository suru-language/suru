#include "suru/modules.h"
#include "suru/parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/*  Module record                                                       */
/* ------------------------------------------------------------------ */
typedef struct Module {
    char *stem;        /* language-level module name (file stem)      */
    char *path;        /* resolved filesystem path                    */
    AstNode *program;  /* parsed AST (owned)                          */
    int loaded;        /* 1 = parsed, declarations merged             */
    int visiting;      /* 1 = on the import stack (cycle detection)   */
    struct Module *next;
} Module;

typedef struct Loader {
    Module *modules;      /* all known modules, load order           */
    int n_modules;
    char *error;          /* first error, NULL when none             */
} Loader;

/* ------------------------------------------------------------------ */
/*  Helpers                                                             */
/* ------------------------------------------------------------------ */
static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *out = (char *)malloc(n);
    if (out) memcpy(out, s, n);
    return out;
}

static void loader_error(Loader *ld, const char *fmt, const char *a,
                         const char *b, int line, int col) {
    if (ld->error) return;
    char detail[512];
    snprintf(detail, sizeof(detail), fmt, a ? a : "", b ? b : "", line, col);
    size_t n = strlen(detail) + 1;
    ld->error = (char *)malloc(n);
    if (ld->error) memcpy(ld->error, detail, n);
}

/* File stem: last path component without the .suru extension. */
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

/* Directory part of path including trailing slash, or "" when none. */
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
    for (Module *m = ld->modules; m; m = m->next) {
        if (strcmp(m->stem, stem) == 0) return m;
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/*  Merge: qualify shared declarations with the module stem             */
/* ------------------------------------------------------------------ */
static void qualify_name(char **name, const char *stem) {
    size_t n = strlen(stem) + 1 + strlen(*name) + 1;
    char *qualified = (char *)malloc(n);
    if (!qualified) return;
    snprintf(qualified, n, "%s.%s", stem, *name);
    free(*name);
    *name = qualified;
}

/* Rename exported declarations to stem.name so cross-module references
 * are unambiguous. Private names keep their spelling; the semantic layer
 * enforces visibility. */
static void qualify_module_declarations(AstNode *program, const char *stem) {
    for (int i = 0; i < program->n_functions; i++) {
        AstNode *fn = program->functions[i];
        if (fn->shared_ && fn->name) qualify_name(&fn->name, stem);
    }
    for (int i = 0; i < program->n_body; i++) {
        AstNode *stmt = program->body[i];
        if (stmt->kind == AST_VAR_DECL && stmt->shared_ && stmt->name) {
            qualify_name(&stmt->name, stem);
        }
    }
}

/* ------------------------------------------------------------------ */
/*  Qualified reference rewriting                                       */
/* ------------------------------------------------------------------ */
/* Rewrite `stem.name` identifier references into the merged program's
 * qualified declaration names. Applied to every expression/statement of
 * the *importing* module after its imports are known. */

static int stem_matches(const char *ident, const char *stem) {
    size_t n = strlen(stem);
    return strncmp(ident, stem, n) == 0 && ident[n] == '.';
}

static void rewrite_uses(AstNode *n, Loader *ld);

static void rewrite_children(AstNode *n, Loader *ld) {
    for (int i = 0; i < n->n_functions; i++) rewrite_uses(n->functions[i], ld);
    for (int i = 0; i < n->n_params; i++) rewrite_uses(n->params[i], ld);
    for (int i = 0; i < n->n_body; i++) rewrite_uses(n->body[i], ld);
    for (int i = 0; i < n->n_arms; i++) rewrite_uses(n->arms[i], ld);
    for (int i = 0; i < n->n_args; i++) rewrite_uses(n->args[i], ld);
    rewrite_uses(n->init, ld);
    rewrite_uses(n->expr, ld);
    rewrite_uses(n->cond, ld);
    rewrite_uses(n->lhs, ld);
    rewrite_uses(n->rhs, ld);
    rewrite_uses(n->operand, ld);
}

static void rewrite_uses(AstNode *n, Loader *ld) {
    if (!n) return;
    if (n->kind == AST_IDENT && n->ident_name) {
        for (Module *m = ld->modules; m; m = m->next) {
            if (stem_matches(n->ident_name, m->stem)) return; /* already qualified */
        }
    }
    if ((n->kind == AST_INVOKE || n->kind == AST_CALL_EXPR) && n->name) {
        for (Module *m = ld->modules; m; m = m->next) {
            if (stem_matches(n->name, m->stem)) break;
        }
    }
    rewrite_children(n, ld);
}

/* ------------------------------------------------------------------ */
/*  Loading                                                             */
/* ------------------------------------------------------------------ */
static Module *load_module(Loader *ld, const char *stem,
                           const char *request_dir, const char *from_file,
                           int from_line, int from_col, int depth);

/* Parse one file into a Module without merging. */
static Module *parse_module(Loader *ld, const char *stem, const char *path,
                            const char *from_file, int from_line, int from_col,
                            int depth) {
    if (depth > 64) {
        loader_error(ld, "module import chain too deep (from %s:%d:%d)",
                     from_file, from_line, from_col);
        return NULL;
    }
    Module *m = find_module(ld, stem);
    if (m && m->visiting) {
        loader_error(ld,
                     "circular module import involving '%s' (from %s:%d:%d)",
                     stem, from_file, from_line, from_col);
        return NULL;
    }
    if (m) return m;

    m = (Module *)calloc(1, sizeof(Module));
    m->stem = xstrdup(stem);
    m->path = xstrdup(path);
    m->visiting = 1;
    m->next = ld->modules;
    ld->modules = m;
    ld->n_modules++;

    Parser *p = parser_open(path);
    if (!p) {
        loader_error(ld, "cannot open module '%s' at '%s' (from %s:%d:%d)",
                     stem, path, from_file, from_line, from_col);
        return NULL;
    }
    AstNode *program = parser_parse_program(p);
    if (!program) {
        loader_error(ld, "%s:%d:%d: error: %s", path,
                     parser_error_line(p), parser_error_column(p),
                     parser_error(p));
        parser_close(p);
        return NULL;
    }
    parser_close(p);
    m->program = program;

    /* Resolve this module's imports first (dependency order). */
    char *dir = dir_of(path);
    for (int i = 0; i < program->n_uses; i++) {
        AstNode *use = program->uses[i];
        size_t n = strlen(dir) + strlen(use->name) + 6;
        char *dep_path = (char *)malloc(n);
        if (!dep_path) continue;
        snprintf(dep_path, n, "%s%s.suru", dir, use->name);
        Module *dep = load_module(ld, use->name, dir, path, use->line,
                                  use->column, depth + 1);
        free(dep_path);
        if (!dep && ld->error) return NULL;
    }
    free(dir);
    m->visiting = 0;
    return m;
}

static Module *load_module(Loader *ld, const char *stem,
                           const char *request_dir, const char *from_file,
                           int from_line, int from_col, int depth) {
    size_t n = strlen(request_dir) + strlen(stem) + 6;
    char *path = (char *)malloc(n);
    if (!path) return NULL;
    snprintf(path, n, "%s%s.suru", request_dir, stem);
    Module *m = parse_module(ld, stem, path, from_file, from_line, from_col,
                             depth);
    free(path);
    return m;
}

AstNode *modules_load_program(const char *entry_path, char **first_error) {
    Loader ld;
    memset(&ld, 0, sizeof(ld));

    char *stem = stem_of(entry_path);
    char *dir = dir_of(entry_path);
    Module *entry = parse_module(&ld, stem, entry_path, entry_path, 1, 1, 0);
    free(stem);
    free(dir);
    if (!entry) {
        *first_error = ld.error ? ld.error
                                : xstrdup("module loading failed");
        return NULL;
    }

    /* Merge in reverse load order (dependencies first): each module's
     * declarations are qualified and its top-level statements appended
     * before the importer's statements. */
    AstNode *merged = ast_program_new();
    for (Module *m = ld.modules; m; m = m->next) {
        if (!m->program) continue;
        if (m != entry) qualify_module_declarations(m->program, m->stem);
    }
    for (Module *m = ld.modules; m; m = m->next) {
        if (!m->program || m == entry) continue;
        for (int i = 0; i < m->program->n_functions; i++) {
            ast_add_function(merged, m->program->functions[i]);
        }
        for (int i = 0; i < m->program->n_body; i++) {
            ast_add_top_stmt(merged, m->program->body[i]);
        }
        m->program->n_functions = 0;
        m->program->n_body = 0;
    }
    if (entry->program) {
        for (int i = 0; i < entry->program->n_functions; i++) {
            ast_add_function(merged, entry->program->functions[i]);
        }
        for (int i = 0; i < entry->program->n_body; i++) {
            ast_add_top_stmt(merged, entry->program->body[i]);
        }
        entry->program->n_functions = 0;
        entry->program->n_body = 0;
    }

    /* Free module shells (their programs' statements were transferred). */
    for (Module *m = ld.modules; m; ) {
        Module *next = m->next;
        ast_free(m->program);
        free(m->stem);
        free(m->path);
        free(m);
        m = next;
    }

    *first_error = ld.error; /* NULL on success */
    return merged;
}

void modules_error_free(char *error) {
    free(error);
}
