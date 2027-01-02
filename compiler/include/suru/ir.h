#ifndef SURU_IR_H
#define SURU_IR_H

#include "suru/ast.h"
#include "suru/semantic.h"

/*
 * SURU-owned intermediate representation (version 0.2).
 *
 * Module -> function -> basic block -> instruction.
 * Variables are explicit named slots (store/load); expressions use
 * SSA-like temporaries %t0, %t1, ... per function.
 */

typedef enum {
    IR_CONST_I64,
    IR_CONST_TEXT,
    IR_CONST_BOOL,
    IR_LOAD,
    IR_STORE,
    IR_BINOP,
    IR_UNOP,
    IR_CALL,
    IR_SHOW,
    IR_BR_COND,
    IR_BR,
    IR_RET,
    IR_UNREACHABLE,
    IR_LIST_MAKE,      /* dest = list; arg_temps[] = elements; a_type = element */
    IR_LIST_AT,        /* dest = element; a_temp = list, b_temp = index */
    IR_LIST_LEN,       /* dest = Int; a_temp = list or map */
    IR_MAP_MAKE,       /* dest = map; arg_temps[] = key0,value0,... */
    IR_MAP_GET,        /* dest = value; a_temp = map, b_temp = key */
    IR_MAP_CONTAINS,   /* dest = Bool; a_temp = map, b_temp = key */
    IR_LIST_APPEND,    /* target = slot; a_temp = value */
    IR_LIST_REPLACE,   /* target = slot; a_temp = index, b_temp = value */
    IR_LIST_REMOVE,    /* target = slot; a_temp = index */
    IR_MAP_INSERT,     /* target = slot; a_temp = key, b_temp = value */
    IR_MAP_REPLACE,    /* target = slot; a_temp = key, b_temp = value */
    IR_MAP_REMOVE,     /* target = slot; a_temp = key */
    IR_SET_MAKE,        /* dest = set; arg_temps[] = elements */
    IR_SET_ADD,         /* target = slot; a_temp = value */
    IR_SET_DISCARD,     /* target = slot; a_temp = value */
    IR_SET_CONTAINS,    /* dest = Bool; a_temp = set, b_temp = value */
    IR_SET_AT,          /* dest = element; a_temp = set, b_temp = index */
    IR_SET_UNION,       /* dest = new set; a_temp, b_temp = operand sets */
    IR_SET_INTERSECTION,/* dest = new set; a_temp, b_temp = operand sets */
    IR_SET_DIFFERENCE,  /* dest = new set; a_temp, b_temp = operand sets */
    IR_TEXT_AT,         /* dest = Text; a_temp = Text, b_temp = Int code-point index */
    IR_TEXT_GATHER,     /* dest = Text; arg_temps[] = List of Text segments */
    IR_TEXT_READ,       /* dest = Text; a_temp = Text path */
    IR_SET_SORTED,      /* dest = List of element; a_temp = Set */
    IR_MAP_SORTED_KEYS, /* dest = List of key; a_temp = Map */
    IR_MAP_KEY_AT,      /* dest = key; a_temp = map, b_temp = index (insertion order) */
    IR_TEXT_JOIN,       /* dest = Text; a_temp, b_temp Texts */
    IR_TEXT_OF,         /* dest = Text; a_temp Int|Bool|Text */
    IR_TEXT_BYTE_LEN,   /* dest = Int; a_temp = Text */
    IR_TEXT_CHAR_AT_BYTE, /* dest = Text; a_temp = Text, b_temp = Int byte offset */
    IR_TEXT_ADVANCE,    /* dest = Int; a_temp = Text, b_temp = Int byte offset */
    IR_ARGS_COUNT,      /* dest = Int; number of user process arguments */
    IR_ARG,             /* dest = Text; a_temp = Int user argument index */
    IR_FAIL_WITH,       /* a_temp = Int exit code, b_temp = Text message */
    IR_FILE_EXISTS,     /* dest = Bool; a_temp = Text path */
    IR_TEXT_CHAR_CODE,   /* dest = Int; a_temp = Text (first char code point) */
    IR_GLOBAL_LOAD,     /* dest = value; target = global slot */
    IR_GLOBAL_INIT,     /* target = global slot; a_temp = value */
    IR_GLOBAL_STORE,    /* target = global slot; a_temp = value (requires init) */
    IR_COLLECTION_DETACH, /* target = slot (make storage unique) */
    IR_COLLECTION_RELEASE /* target = slot (release one reference) */
} IrOp;

typedef struct {
    IrOp op;
    int line;            /* source line where available (0 = unknown) */
    /* Destination temp index, or -1 for instructions without a result. */
    int dest;
    SuruType dest_type;

    /* Operand A (and B for binary ops). For STORE, A is the source value. */
    int a_temp;          /* >=0 if temp operand */
    const char *a_var;   /* if a_temp < 0 and op uses a var */
    long a_int;          /* immediates */
    const char *a_text;  /* text literal content */
    int a_bool;
    SuruType a_type;

    int b_temp;
    SuruType b_type;

    SuruOp binop;        /* for IR_BINOP */
    SuruOp unop;         /* for IR_UNOP */

    /* IR_CALL: target = callee name; args are temps in arg_temps[0..n_args). */
    const char *target;
    int *arg_temps;
    int n_args;

    const char *target2;  /* false label (BR_COND) */
} IrInstr;

typedef struct IrBlock {
    char *label;
    IrInstr *instrs;
    int n_instrs;
    int cap_instrs;
} IrBlock;

typedef struct IrParam {
    char *name;
    SuruType type;
} IrParam;

typedef struct IrFunction {
    char *name;
    IrParam *params;
    int n_params;
    SuruType ret_type;       /* TYPE_NOTHING for void functions */
    IrBlock *blocks;
    int n_blocks;
    int cap_blocks;
} IrFunction;

typedef struct IrGlobal {
    char *slot;          /* unique slot name used by load/store targets */
    char *name;          /* source name (diagnostics) */
    SuruType type;
    int mutable_;
} IrGlobal;

typedef struct IrModule {
    IrFunction *functions;
    int n_functions;
    int cap_functions;
    IrGlobal *globals;
    int n_globals;
    int cap_globals;
    char *source_file;   /* optional; used for runtime diagnostics */
    int bounded_mode;    /* 0.15: strict bounded-memory prototype mode */
    long long bounded_stack_limit; /* 0 => default 1 MiB */
} IrModule;

/* Attach the source file name used in runtime error messages. */
void ir_set_source_file(IrModule *m, const char *file);

/* Lower a validated AST program into IR. Returns module or NULL. */
IrModule *ir_lower(const AstNode *program);
void ir_free(IrModule *m);

/* Verify IR; returns 1 valid, 0 invalid (message in *err_out, malloc'ed). */
int ir_verify(const IrModule *m, char **err_out);

/* Compiler-internal ownership contract override (not serialized in SIR 1).
 * Used by the 0.14 ownership fixture harness to model borrowed parameters
 * (param_index >= 0) or a borrowed return (param_index == -1). Normal
 * lowering uses the default owned-parameter/owned-return convention. */
typedef struct {
    const char *function;
    int param_index;
    int borrowed;
} IrOwnershipContract;

/* Ownership-only verification (C parity pass). Returns 1 when valid; on
 * failure returns 0 and optionally provides the canonical class and a
 * diagnostic message (both malloc'ed; caller frees). */
int ir_ownership_verify(const IrModule *m, char **class_out, char **err_out);
int ir_ownership_verify_with_contracts(const IrModule *m,
                                       const IrOwnershipContract *contracts,
                                       int n_contracts,
                                       char **class_out, char **err_out);

/* 0.15 bounded-memory provenance/escape/slice verification (compiler-
 * internal side model; SIR 1 unchanged). Returns 1 valid, 0 invalid. */
int ir_bounded_verify(const IrModule *m, char **class_out, char **err_out);
int ir_bounded_verify_diag(const IrModule *m, char **class_out,
                           char **err_out, char **detail_out);
/* Canonical single-line bounded diagnostic detail from the last ir_verify
 * failure, or NULL when unavailable. Owned by the verifier (do not free). */
const char *ir_last_verify_detail(void);

/* Pretty-print the module (for debugging / tests). */
void ir_dump(const IrModule *m);

#endif /* SURU_IR_H */
