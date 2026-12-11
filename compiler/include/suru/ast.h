#ifndef SURU_AST_H
#define SURU_AST_H

/*
 * SURU abstract syntax tree (version 0.1).
 *
 * A single node struct covers all node kinds; the `kind` tag determines
 * which fields are meaningful. Memory for strings is owned by the node
 * and released by ast_free.
 */

typedef enum {
    AST_PROGRAM,
    AST_FUNC_DECL,
    AST_VAR_DECL,     /* hold / vary */
    AST_ASSIGN,       /* set x to e  */
    AST_SHOW,
    AST_CHOOSE,
    AST_WHEN_ARM,
    AST_OTHERWISE_ARM,
    AST_INVOKE,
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
    AstNode **functions;
    int n_functions;

    /* AST_FUNC_DECL */
    char *name;                 /* also used by AST_INVOKE (callee)     */
    AstNode **body;             /* also used by AST_WHEN/OTHERWISE arms */
    int n_body;

    /* AST_VAR_DECL */
    int mutable;                /* 0 = hold, 1 = vary */
    AstNode *init;              /* initializer expression */

    /* AST_ASSIGN */
    char *target;               /* variable name being assigned */

    /* AST_SHOW */
    AstNode *expr;

    /* AST_CHOOSE */
    AstNode **arms;             /* when arms; otherwise arm last if present */
    int n_arms;

    /* AST_WHEN_ARM */
    AstNode *cond;

    /* AST_BINARY / AST_UNARY */
    SuruOp op;
    AstNode *lhs;
    AstNode *rhs;

    /* AST_UNARY / AST_BINARY single operand */
    AstNode *operand;

    /* AST_IDENT */
    char *ident_name;

    /* Literals */
    long int_value;             /* AST_INT_LIT  */
    char *text_value;           /* AST_TEXT_LIT */
    int bool_value;             /* AST_BOOL_LIT */
};

/* Node constructors. All return heap-allocated nodes. */
AstNode *ast_program_new(void);
AstNode *ast_func_new(const char *name, int line, int column);
AstNode *ast_var_new(const char *name, int mutable_, AstNode *init,
                     int line, int column);
AstNode *ast_assign_new(const char *target, AstNode *value,
                        int line, int column);
AstNode *ast_show_new(AstNode *expr, int line, int column);
AstNode *ast_choose_new(AstNode **arms, int n_arms, int line, int column);
AstNode *ast_when_new(AstNode *cond, AstNode **body, int n_body,
                      int line, int column);
AstNode *ast_otherwise_new(AstNode **body, int n_body, int line, int column);
AstNode *ast_invoke_new(const char *callee, int line, int column);
AstNode *ast_binary_new(SuruOp op, AstNode *lhs, AstNode *rhs,
                        int line, int column);
AstNode *ast_unary_new(SuruOp op, AstNode *operand, int line, int column);
AstNode *ast_ident_new(const char *name, int line, int column);
AstNode *ast_int_new(long value, int line, int column);
AstNode *ast_text_new(char *value /* takes ownership */, int line, int column);
AstNode *ast_bool_new(int value, int line, int column);

/* Child list management (grows node->body/functions/arms). */
void ast_add_function(AstNode *program, AstNode *fn);
void ast_add_body_stmt(AstNode *node, AstNode *stmt);
void ast_add_arm(AstNode *choose, AstNode *arm);

/* Free an entire tree (recursively). Safe to call with NULL. */
void ast_free(AstNode *node);

/* C11-safe owned string copy (strdup is POSIX, not C11). */
char *suru_strdup(const char *s);

/* Debugging: pretty-print the tree to stdout. */
void ast_dump(const AstNode *node, int indent);

const char *ast_kind_to_string(AstKind kind);
const char *suru_op_to_string(SuruOp op);

#endif /* SURU_AST_H */
