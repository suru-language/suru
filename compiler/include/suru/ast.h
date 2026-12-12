#ifndef SURU_AST_H
#define SURU_AST_H

/*
 * SURU abstract syntax tree (version 0.2).
 *
 * A single node struct covers all node kinds; the `kind` tag determines
 * which fields are meaningful. Memory for strings is owned by the node
 * and released by ast_free.
 */

#include <stddef.h>

/* Shared type vocabulary (semantic.h re-exports this enum). */
typedef enum {
    TYPE_NONE,
    TYPE_INT,
    TYPE_TEXT,
    TYPE_BOOL,
    TYPE_LIST_INT,
    TYPE_LIST_TEXT,
    TYPE_LIST_BOOL,
    /* Map of K to V (scalar K/V only in 0.4; nested types deferred). */
    TYPE_MAP_INT_INT,
    TYPE_MAP_INT_TEXT,
    TYPE_MAP_INT_BOOL,
    TYPE_MAP_TEXT_INT,
    TYPE_MAP_TEXT_TEXT,
    TYPE_MAP_TEXT_BOOL,
    TYPE_MAP_BOOL_INT,
    TYPE_MAP_BOOL_TEXT,
    TYPE_MAP_BOOL_BOOL,
    TYPE_NOTHING,
    TYPE_ERROR
} SuruType;

/* Collection type helpers (flat scalar element/key/value types only). */
int suru_type_is_list(SuruType type);
SuruType suru_list_element_type(SuruType list_type);
SuruType suru_list_type_of(SuruType element_type);

int suru_type_is_map(SuruType type);
SuruType suru_map_key_type(SuruType map_type);
SuruType suru_map_value_type(SuruType map_type);
SuruType suru_map_type_of(SuruType key_type, SuruType value_type);

int suru_type_is_collection(SuruType type);

typedef enum {
    AST_PROGRAM,
    AST_FUNC_DECL,
    AST_PARAM,        /* function parameter (name + type) */
    AST_VAR_DECL,     /* hold / vary */
    AST_ASSIGN,       /* set x to e  */
    AST_SHOW,
    AST_GIVE,         /* give / give expr */
    AST_CHOOSE,
    AST_WHEN_ARM,
    AST_OTHERWISE_ARM,
    AST_REPEAT,       /* repeat while cond ... finish repeat */
    AST_EACH,         /* repeat each name in collection ... finish repeat */
    AST_LEAVE,        /* leave repeat */
    AST_SKIP,         /* skip repeat */
    AST_INVOKE,       /* statement call: invoke name using args */
    AST_CALL_EXPR,    /* invocation in expression position */
    AST_LIST_LIT,     /* list{e1, e2, ...} */
    AST_LIST_INDEX,   /* collection at index */
    AST_MAP_LIT,      /* map{k1 to v1, ...} */
    AST_MAP_ENTRY,    /* key to value pair inside a map literal */
    AST_EMPTY_COLLECTION, /* empty List of T / Map of K to V */
    AST_BINARY,
    AST_UNARY,
    AST_IDENT,
    AST_INT_LIT,
    AST_TEXT_LIT,
    AST_BOOL_LIT
} AstKind;

/* Operators for AST_BINARY / AST_UNARY. */
typedef enum {
    OP_NONE = 0,
    OP_PLUS,
    OP_MINUS,          /* binary subtraction and unary negation */
    OP_TIMES,
    OP_DIVIDED_BY,
    OP_REMAINDER_OF,
    OP_ABOVE,
    OP_BELOW,
    OP_AT_LEAST,
    OP_AT_MOST,
    OP_IS,
    OP_DIFFERS_FROM,
    OP_AND,
    OP_OR,
    OP_NOT
} SuruOp;

typedef struct AstNode AstNode;

struct AstNode {
    AstKind kind;
    int line;
    int column;

    /* AST_PROGRAM */
    AstNode **functions;        /* weave declarations (source order)      */
    int n_functions;

    /* Statement lists: program top-level, function body,
       when/otherwise arm bodies, repeat body (per kind). */
    AstNode **body;
    int n_body;

    /* AST_FUNC_DECL (+ callee name for AST_INVOKE / AST_CALL_EXPR) */
    char *name;
    AstNode **params;           /* AST_PARAM nodes                        */
    int n_params;
    SuruType ret_type;          /* TYPE_NOTHING when no `gives` clause    */

    /* AST_PARAM declared type; AST_EMPTY_COLLECTION collection type */
    SuruType param_type;
    SuruType collection_type;

    /* AST_VAR_DECL */
    int mutable_;               /* 0 = hold, 1 = vary */
    AstNode *init;              /* initializer expression */

    /* AST_ASSIGN */
    char *target;               /* variable name being assigned */

    /* AST_SHOW / AST_GIVE (expr NULL for bare give) */
    AstNode *expr;

    /* AST_CHOOSE */
    AstNode **arms;             /* when arms; otherwise arm last if present */
    int n_arms;

    /* AST_WHEN_ARM / AST_REPEAT condition */
    AstNode *cond;

    /* AST_BINARY */
    SuruOp op;
    AstNode *lhs;
    AstNode *rhs;

    /* AST_UNARY */
    AstNode *operand;

    /* AST_IDENT */
    char *ident_name;

    /* AST_INVOKE / AST_CALL_EXPR arguments */
    AstNode **args;
    int n_args;

    /* Literals */
    long int_value;             /* AST_INT_LIT  */
    char *text_value;           /* AST_TEXT_LIT */
    int bool_value;             /* AST_BOOL_LIT */
};

/* Node constructors. All return heap-allocated nodes. */
AstNode *ast_program_new(void);
AstNode *ast_func_new(const char *name, int line, int column);
AstNode *ast_param_new(const char *name, SuruType type, int line, int column);
AstNode *ast_var_new(const char *name, int mutable_, AstNode *init,
                     int line, int column);
AstNode *ast_assign_new(const char *target, AstNode *value,
                        int line, int column);
AstNode *ast_show_new(AstNode *expr, int line, int column);
AstNode *ast_give_new(AstNode *expr, int line, int column);
AstNode *ast_choose_new(AstNode **arms, int n_arms, int line, int column);
AstNode *ast_when_new(AstNode *cond, AstNode **body, int n_body,
                      int line, int column);
AstNode *ast_otherwise_new(AstNode **body, int n_body, int line, int column);
AstNode *ast_repeat_new(AstNode *cond, AstNode **body, int n_body,
                        int line, int column);
AstNode *ast_each_new(const char *var_name, AstNode *collection,
                      AstNode **body, int n_body, int line, int column);
AstNode *ast_leave_new(int line, int column);
AstNode *ast_skip_new(int line, int column);
AstNode *ast_invoke_new(const char *callee, AstNode **args, int n_args,
                        int line, int column);
AstNode *ast_call_new(const char *callee, AstNode **args, int n_args,
                      int line, int column);
AstNode *ast_list_new(AstNode **elements, int n_elements,
                      int line, int column);
AstNode *ast_list_index_new(AstNode *collection, AstNode *index,
                            int line, int column);
AstNode *ast_map_new(AstNode **entries, int n_entries, int line, int column);
AstNode *ast_map_entry_new(AstNode *key, AstNode *value, int line, int column);
AstNode *ast_empty_collection_new(SuruType collection_type,
                                  int line, int column);
AstNode *ast_binary_new(SuruOp op, AstNode *lhs, AstNode *rhs,
                        int line, int column);
AstNode *ast_unary_new(SuruOp op, AstNode *operand, int line, int column);
AstNode *ast_ident_new(const char *name, int line, int column);
AstNode *ast_int_new(long value, int line, int column);
AstNode *ast_text_new(char *value /* takes ownership */, int line, int column);
AstNode *ast_bool_new(int value, int line, int column);

/* Child list management. */
void ast_add_function(AstNode *program, AstNode *fn);
void ast_add_body_stmt(AstNode *node, AstNode *stmt);
void ast_add_top_stmt(AstNode *program, AstNode *stmt);
void ast_add_arm(AstNode *choose, AstNode *arm);
void ast_add_param(AstNode *fn, AstNode *param);
void ast_add_arg(AstNode *call, AstNode *arg);

/* Free an entire tree (recursively). Safe to call with NULL. */
void ast_free(AstNode *node);

/* C11-safe owned string copy (strdup is POSIX, not C11). */
char *suru_strdup(const char *s);

/* Debugging: pretty-print the tree to stdout. */
void ast_dump(const AstNode *node, int indent);

const char *ast_kind_to_string(AstKind kind);
const char *suru_op_to_string(SuruOp op);
const char *suru_type_to_string(SuruType type);

#endif /* SURU_AST_H */
