#ifndef SURU_MODULES_H
#define SURU_MODULES_H

#include "suru/ast.h"

/*
 * Load a program and its imported modules.
 *
 * `entry_path` is the main source file. Each `use <stem>` declaration
 * resolves to `<search_dir>/<stem>.suru`, where search_dir is the directory
 * of the importing file. Modules are loaded once, in dependency order, and
 * their declarations are qualified as `<stem>.<name>` in the merged program.
 *
 * On success returns the merged AST_PROGRAM (owned by the caller) and sets
 * *first_error to NULL. On failure returns NULL and sets *first_error to a
 * malloc'ed diagnostic string.
 *
 * Module executable statements (top-level non-declarations) are appended
 * after the entry module's statements in dependency order, so every
 * imported module's top level runs exactly once before the importer's
 * remaining statements. A module is initialized before any module that
 * imports it.
 */
AstNode *modules_load_program(const char *entry_path, char **first_error);

/* Free a diagnostic string returned by modules_load_program. */
void modules_error_free(char *error);

#endif /* SURU_MODULES_H */
