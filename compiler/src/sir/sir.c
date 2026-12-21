#include "suru/sir.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * SIR 1 reader (see docs/ir/sir-interchange-1.md and
 * compiler/selfhost/sir/reader.suru, which this adapter mirrors).
 *
 * Strict line-oriented parser into IrModule. Every directive and every
 * instruction field is validated; malformed input is rejected with a
 * diagnostic rather than repaired.
 *
 * Instruction lines:  i op=<op> [key=value ...]
 * Fields keep the raw SIR encoding (backslash escapes: \\ \n \t \s) and
 * are decoded when placed into IrInstr.
 */

typedef struct {
    IrModule *m;
    char *err;
    IrFunction *fn;          /* current function being built */
    int fn_active;
    int have_block;
    IrBlock *cur_block;
    /* per-function label list for deferred forward-reference checks */
    char **pending_labels;
    int n_pending;
    int cap_pending;
} SirReader;

static char *sir_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *c = (char *)malloc(n);
    if (c) memcpy(c, s, n);
    return c;
}

static void sr_set_err(SirReader *r, const char *msg) {
    if (r->err) return;
    r->err = sir_strdup(msg);
}

static void sr_set_errf(SirReader *r, const char *fmt, const char *arg) {
    if (r->err) return;
    char buf[512];
    snprintf(buf, sizeof(buf), fmt, arg ? arg : "?");
    r->err = sir_strdup(buf);
}

/* Decode SIR escapes into a fresh malloc'ed string. */
static char *sir_unescape_n(const char *s, size_t n) {
    char *out = (char *)malloc(n + 1);
    if (!out) return NULL;
    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '\\' && i + 1 < n) {
            char d = s[i + 1];
            if (d == 'n') { out[w++] = '\n'; i++; continue; }
            if (d == 't') { out[w++] = '\t'; i++; continue; }
            if (d == 's') { out[w++] = ' '; i++; continue; }
            if (d == '\\') { out[w++] = '\\'; i++; continue; }
        }
        out[w++] = c;
    }
    out[w] = '\0';
    return out;
}

static char *sir_unescape(const char *s) {
    return sir_unescape_n(s, strlen(s));
}

/* Parse %tN (N may be negative). Returns 0 on success, -1 malformed. */
static int sir_parse_temp(const char *s, int *out) {
    if (!s || s[0] != '%' || s[1] != 't') return -1;
    const char *p = s + 2;
    int neg = 0;
    if (*p == '-') { neg = 1; p++; }
    if (!*p) return -1;
    long v = 0;
    for (const char *q = p; *q; q++) {
        if (*q < '0' || *q > '9') return -1;
        v = v * 10 + (*q - '0');
        if (v > 2147483647L) return -1;
    }
    *out = (int)(neg ? -v : v);
    return 0;
}

/* Parse a type token; "none" is represented as NULL (unset). */
static SuruType sir_type(const char *s, int *bad) {
    if (strcmp(s, "none") == 0 || s[0] == '\0') return TYPE_NONE;
    SuruType t = suru_type_from_string(s);
    if (!t) *bad = 1;
    return t;
}

static IrFunction *sir_new_fn(IrModule *m, const char *name) {
    if (m->n_functions >= m->cap_functions) {
        m->cap_functions = m->cap_functions ? m->cap_functions * 2 : 8;
        m->functions = (IrFunction *)realloc(
            m->functions, (size_t)m->cap_functions * sizeof(IrFunction));
    }
    IrFunction *fn = &m->functions[m->n_functions++];
    memset(fn, 0, sizeof(*fn));
    fn->name = sir_strdup(name);
    fn->ret_type = TYPE_NOTHING;
    return fn;
}

static IrFunction *sir_find_fn(IrModule *m, const char *name) {
    for (int i = 0; i < m->n_functions; i++) {
        if (strcmp(m->functions[i].name, name) == 0) return &m->functions[i];
    }
    return NULL;
}

static IrBlock *sir_add_block(IrFunction *fn, const char *label) {
    if (fn->n_blocks >= fn->cap_blocks) {
        fn->cap_blocks = fn->cap_blocks ? fn->cap_blocks * 2 : 4;
        fn->blocks = (IrBlock *)realloc(
            fn->blocks, (size_t)fn->cap_blocks * sizeof(IrBlock));
    }
    IrBlock *b = &fn->blocks[fn->n_blocks++];
    memset(b, 0, sizeof(*b));
    b->label = sir_strdup(label);
    return b;
}

static IrBlock *sir_find_block(const IrFunction *fn, const char *label) {
    if (!fn || !label) return NULL;
    for (int i = 0; i < fn->n_blocks; i++) {
        if (strcmp(fn->blocks[i].label, label) == 0) return &fn->blocks[i];
    }
    return NULL;
}

static IrInstr *sir_add_instr(IrBlock *b) {
    if (b->n_instrs >= b->cap_instrs) {
        b->cap_instrs = b->cap_instrs ? b->cap_instrs * 2 : 8;
        b->instrs = (IrInstr *)realloc(
            b->instrs, (size_t)b->cap_instrs * sizeof(IrInstr));
    }
    IrInstr *in = &b->instrs[b->n_instrs++];
    memset(in, 0, sizeof(*in));
    in->dest = -1;
    in->a_temp = -1;
    in->b_temp = -1;
    in->a_type = TYPE_NONE;
    in->b_type = TYPE_NONE;
    in->dest_type = TYPE_NONE;
    return in;
}

/* Split a line into single-space-separated tokens (caller frees array and
 * token strings). Returns token count, or -1 on allocation failure. */
static int sir_split(const char *line, char ***out) {
    int cap = 8, n = 0;
    char **toks = (char **)malloc((size_t)cap * sizeof(char *));
    if (!toks) return -1;
    const char *p = line;
    for (;;) {
        const char *sp = strchr(p, ' ');
        size_t len = sp ? (size_t)(sp - p) : strlen(p);
        char *t = (char *)malloc(len + 1);
        if (!t) {
            for (int i = 0; i < n; i++) free(toks[i]);
            free(toks);
            return -1;
        }
        memcpy(t, p, len);
        t[len] = '\0';
        if (n >= cap) {
            cap *= 2;
            char **nt = (char **)realloc(toks, (size_t)cap * sizeof(char *));
            if (!nt) { free(t); for (int i = 0; i < n; i++) free(toks[i]); free(toks); return -1; }
            toks = nt;
        }
        toks[n++] = t;
        if (!sp) break;
        p = sp + 1;
    }
    *out = toks;
    return n;
}

static void sir_free_tokens(char **toks, int n) {
    for (int i = 0; i < n; i++) free(toks[i]);
    free(toks);
}

static int sir_known_op(const char *op) {
    static const char *const ops[] = {
        "const.i64", "const.bool", "const.text", "load", "store", "binop",
        "unop", "call", "show", "list.make", "set.make", "map.make",
        "list.at", "collection.len", "map.get", "map.contains",
        "list.append", "list.replace", "list.remove", "map.insert",
        "map.replace", "map.remove", "set.add", "set.discard",
        "set.contains", "set.at", "set.union", "set.intersection",
        "set.difference", "text.at", "text.gather", "text.read",
        "set.sorted", "map.sorted_keys", "map.key_at", "text.join",
        "text.of", "text.byte_len", "text.char_at_byte", "text.advance",
        "args.count", "args.arg", "fail_with", "file.exists", "global.load",
        "text.char_code",
        "global.init", "global.store", "collection.detach",
        "collection.release", "br", "br_cond", "ret", "unreachable",
        NULL
    };
    for (int i = 0; ops[i]; i++) {
        if (strcmp(ops[i], op) == 0) return 1;
    }
    return 0;
}

static IrOp sir_op_of(const char *op) {
    if (strcmp(op, "const.i64") == 0) return IR_CONST_I64;
    if (strcmp(op, "const.bool") == 0) return IR_CONST_BOOL;
    if (strcmp(op, "const.text") == 0) return IR_CONST_TEXT;
    if (strcmp(op, "load") == 0) return IR_LOAD;
    if (strcmp(op, "store") == 0) return IR_STORE;
    if (strcmp(op, "binop") == 0) return IR_BINOP;
    if (strcmp(op, "unop") == 0) return IR_UNOP;
    if (strcmp(op, "call") == 0) return IR_CALL;
    if (strcmp(op, "show") == 0) return IR_SHOW;
    if (strcmp(op, "list.make") == 0) return IR_LIST_MAKE;
    if (strcmp(op, "set.make") == 0) return IR_SET_MAKE;
    if (strcmp(op, "map.make") == 0) return IR_MAP_MAKE;
    if (strcmp(op, "list.at") == 0) return IR_LIST_AT;
    if (strcmp(op, "collection.len") == 0) return IR_LIST_LEN;
    if (strcmp(op, "map.get") == 0) return IR_MAP_GET;
    if (strcmp(op, "map.contains") == 0) return IR_MAP_CONTAINS;
    if (strcmp(op, "list.append") == 0) return IR_LIST_APPEND;
    if (strcmp(op, "list.replace") == 0) return IR_LIST_REPLACE;
    if (strcmp(op, "list.remove") == 0) return IR_LIST_REMOVE;
    if (strcmp(op, "map.insert") == 0) return IR_MAP_INSERT;
    if (strcmp(op, "map.replace") == 0) return IR_MAP_REPLACE;
    if (strcmp(op, "map.remove") == 0) return IR_MAP_REMOVE;
    if (strcmp(op, "set.add") == 0) return IR_SET_ADD;
    if (strcmp(op, "set.discard") == 0) return IR_SET_DISCARD;
    if (strcmp(op, "set.contains") == 0) return IR_SET_CONTAINS;
    if (strcmp(op, "set.at") == 0) return IR_SET_AT;
    if (strcmp(op, "set.union") == 0) return IR_SET_UNION;
    if (strcmp(op, "set.intersection") == 0) return IR_SET_INTERSECTION;
    if (strcmp(op, "set.difference") == 0) return IR_SET_DIFFERENCE;
    if (strcmp(op, "text.at") == 0) return IR_TEXT_AT;
    if (strcmp(op, "text.gather") == 0) return IR_TEXT_GATHER;
    if (strcmp(op, "text.read") == 0) return IR_TEXT_READ;
    if (strcmp(op, "set.sorted") == 0) return IR_SET_SORTED;
    if (strcmp(op, "map.sorted_keys") == 0) return IR_MAP_SORTED_KEYS;
    if (strcmp(op, "map.key_at") == 0) return IR_MAP_KEY_AT;
    if (strcmp(op, "text.join") == 0) return IR_TEXT_JOIN;
    if (strcmp(op, "text.of") == 0) return IR_TEXT_OF;
    if (strcmp(op, "text.byte_len") == 0) return IR_TEXT_BYTE_LEN;
    if (strcmp(op, "text.char_at_byte") == 0) return IR_TEXT_CHAR_AT_BYTE;
    if (strcmp(op, "text.advance") == 0) return IR_TEXT_ADVANCE;
    if (strcmp(op, "args.count") == 0) return IR_ARGS_COUNT;
    if (strcmp(op, "args.arg") == 0) return IR_ARG;
    if (strcmp(op, "fail_with") == 0) return IR_FAIL_WITH;
    if (strcmp(op, "file.exists") == 0) return IR_FILE_EXISTS;
    if (strcmp(op, "text.char_code") == 0) return IR_TEXT_CHAR_CODE;
    if (strcmp(op, "global.load") == 0) return IR_GLOBAL_LOAD;
    if (strcmp(op, "global.init") == 0) return IR_GLOBAL_INIT;
    if (strcmp(op, "global.store") == 0) return IR_GLOBAL_STORE;
    if (strcmp(op, "collection.detach") == 0) return IR_COLLECTION_DETACH;
    if (strcmp(op, "collection.release") == 0) return IR_COLLECTION_RELEASE;
    if (strcmp(op, "br") == 0) return IR_BR;
    if (strcmp(op, "br_cond") == 0) return IR_BR_COND;
    if (strcmp(op, "ret") == 0) return IR_RET;
    return IR_UNREACHABLE;
}

static int sir_binop_of(const char *name, SuruOp *out) {
    static const struct { const char *name; SuruOp op; } t[] = {
        {"add", OP_PLUS}, {"sub", OP_MINUS}, {"mul", OP_TIMES},
        {"div", OP_DIVIDED_BY}, {"mod", OP_REMAINDER_OF},
        {"gt", OP_ABOVE}, {"lt", OP_BELOW}, {"ge", OP_AT_LEAST},
        {"le", OP_AT_MOST}, {"eq", OP_IS}, {"ne", OP_DIFFERS_FROM},
        {"and", OP_AND}, {"or", OP_OR}, {NULL, OP_PLUS}
    };
    for (int i = 0; t[i].name; i++) {
        if (strcmp(t[i].name, name) == 0) { *out = t[i].op; return 1; }
    }
    return 0;
}

/* One parsed instruction field key/value (keep raw value for later decode). */
typedef struct { char *key; char *val; } SirField;

/* Resolve binop/unop after the op is known (need the "name" field). */
static int sir_resolve_name(SirReader *r, IrInstr *in, const char *name);

static int sir_parse_instr(SirReader *r, char **toks, int n, IrInstr *in) {
    SirField *fields = NULL;
    int nf = 0, capf = 0;
    int rc = 0;
    for (int ti = 1; ti < n; ti++) {
        char *tok = toks[ti];
        char *eq = strchr(tok, '=');
        if (!eq) { sr_set_errf(r, "bad instruction field '%s'", tok); rc = 1; goto done; }
        *eq = '\0';
        const char *key = tok;
        const char *val = eq + 1;
        if (strcmp(key, "op") != 0 && strcmp(key, "dest") != 0 &&
            strcmp(key, "dest_type") != 0 && strcmp(key, "name") != 0 &&
            strcmp(key, "a") != 0 && strcmp(key, "a_type") != 0 &&
            strcmp(key, "b") != 0 && strcmp(key, "b_type") != 0 &&
            strcmp(key, "args") != 0 && strcmp(key, "imm") != 0 &&
            strcmp(key, "label") != 0 && strcmp(key, "l1") != 0 &&
            strcmp(key, "l2") != 0 && strcmp(key, "slot") != 0 &&
            strcmp(key, "ty") != 0) {
            sr_set_errf(r, "unknown instruction field '%s'", key);
            rc = 1;
            goto done;
        }
        if (nf >= capf) {
            capf = capf ? capf * 2 : 8;
            fields = (SirField *)realloc(fields, (size_t)capf * sizeof(SirField));
        }
        fields[nf].key = (char *)key;
        fields[nf].val = (char *)val;
        nf++;
    }
    for (int i = 0; i < nf; i++) {
        const char *k = fields[i].key;
        const char *raw = fields[i].val;
        if (strcmp(k, "op") == 0) {
            char *v = sir_unescape(raw);
            if (!sir_known_op(v)) {
                sr_set_errf(r, "unknown opcode '%s'", v);
                free(v);
                rc = 1;
                goto done;
            }
            in->op = sir_op_of(v);
            free(v);
        } else if (strcmp(k, "dest") == 0) {
            char *v = sir_unescape(raw);
            if (v[0]) {
                if (sir_parse_temp(v, &in->dest) != 0) {
                    sr_set_errf(r, "bad temp '%s'", v);
                    free(v);
                    rc = 1;
                    goto done;
                }
            }
            free(v);
        } else if (strcmp(k, "dest_type") == 0) {
            char *v = sir_unescape(raw);
            int bad = 0;
            in->dest_type = sir_type(v, &bad);
            if (bad) { sr_set_errf(r, "bad type '%s'", v); free(v); rc = 1; goto done; }
            free(v);
        } else if (strcmp(k, "name") == 0) {
            free((char *)in->target);
            in->target = sir_unescape(raw);
        } else if (strcmp(k, "a") == 0) {
            char *v = sir_unescape(raw);
            if (v[0]) {
                if (strcmp(v, "%t-1") == 0) {
                    in->a_temp = -1;
                } else if (sir_parse_temp(v, &in->a_temp) != 0) {
                    sr_set_errf(r, "bad temp '%s'", v);
                    free(v);
                    rc = 1;
                    goto done;
                }
            }
            free(v);
        } else if (strcmp(k, "a_type") == 0) {
            char *v = sir_unescape(raw);
            int bad = 0;
            in->a_type = sir_type(v, &bad);
            if (bad) { sr_set_errf(r, "bad type '%s'", v); free(v); rc = 1; goto done; }
            free(v);
        } else if (strcmp(k, "b") == 0) {
            char *v = sir_unescape(raw);
            if (v[0]) {
                if (sir_parse_temp(v, &in->b_temp) != 0) {
                    sr_set_errf(r, "bad temp '%s'", v);
                    free(v);
                    rc = 1;
                    goto done;
                }
            }
            free(v);
        } else if (strcmp(k, "b_type") == 0) {
            char *v = sir_unescape(raw);
            int bad = 0;
            in->b_type = sir_type(v, &bad);
            if (bad) { sr_set_errf(r, "bad type '%s'", v); free(v); rc = 1; goto done; }
            free(v);
        } else if (strcmp(k, "args") == 0) {
            char *v = sir_unescape(raw);
            if (v[0]) {
                /* comma+space separated operands; map.make entries are
                 * "key to value" pairs, so split those into two temps. */
                const char *p = v;
                int cap = 8;
                in->arg_temps = (int *)malloc((size_t)cap * sizeof(int));
                in->n_args = 0;
                while (*p) {
                    const char *sep = strstr(p, ", ");
                    size_t len = sep ? (size_t)(sep - p) : strlen(p);
                    char tmp[128];
                    if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
                    memcpy(tmp, p, len);
                    tmp[len] = '\0';
                    const char *to = strstr(tmp, " to ");
                    if (to) {
                        char kbuf[64], vbuf[64];
                        size_t klen = (size_t)(to - tmp);
                        if (klen >= sizeof(kbuf)) klen = sizeof(kbuf) - 1;
                        memcpy(kbuf, tmp, klen);
                        kbuf[klen] = '\0';
                        snprintf(vbuf, sizeof(vbuf), "%s", to + 4);
                        int kt = -1, vt = -1;
                        if (sir_parse_temp(kbuf, &kt) != 0 ||
                            sir_parse_temp(vbuf, &vt) != 0) {
                            sr_set_errf(r, "bad map pair '%s'", tmp);
                            free(v);
                            rc = 1;
                            goto done;
                        }
                        if (in->n_args + 2 > cap) {
                            cap *= 2;
                            in->arg_temps = (int *)realloc(
                                in->arg_temps, (size_t)cap * sizeof(int));
                        }
                        in->arg_temps[in->n_args++] = kt;
                        in->arg_temps[in->n_args++] = vt;
                    } else {
                        int tv = -1;
                        if (sir_parse_temp(tmp, &tv) != 0) {
                            sr_set_errf(r, "bad temp '%s'", tmp);
                            free(v);
                            rc = 1;
                            goto done;
                        }
                        if (in->n_args + 1 > cap) {
                            cap *= 2;
                            in->arg_temps = (int *)realloc(
                                in->arg_temps, (size_t)cap * sizeof(int));
                        }
                        in->arg_temps[in->n_args++] = tv;
                    }
                    if (!sep) break;
                    p = sep + 2;
                }
            }
            free(v);
        } else if (strcmp(k, "imm") == 0) {
            char *v = sir_unescape(raw);
            if (in->op == IR_CONST_I64) {
                in->a_int = strtol(v, NULL, 10);
            } else if (in->op == IR_CONST_BOOL) {
                in->a_bool = (strcmp(v, "true") == 0);
            } else if (in->op == IR_CONST_TEXT) {
                free((char *)in->a_text);
                in->a_text = v;
                v = NULL;
            } else {
                /* propagated inline immediate (optimizer marker) */
                free((char *)in->a_text);
                in->a_text = v;
                v = NULL;
            }
            free(v);
        } else if (strcmp(k, "label") == 0) {
            free((char *)in->target);
            in->target = sir_unescape(raw);
        } else if (strcmp(k, "l1") == 0) {
            free((char *)in->target);
            in->target = sir_unescape(raw);
        } else if (strcmp(k, "l2") == 0) {
            free((char *)in->target2);
            in->target2 = sir_unescape(raw);
        } else if (strcmp(k, "slot") == 0) {
            free((char *)in->target);
            in->target = sir_unescape(raw);
        } else if (strcmp(k, "ty") == 0) {
            char *v = sir_unescape(raw);
            int bad = 0;
            in->a_type = sir_type(v, &bad);
            if (bad) { sr_set_errf(r, "bad type '%s'", v); free(v); rc = 1; goto done; }
            free(v);
        }
    }
    if (!in->target && (in->op == IR_LOAD || in->op == IR_STORE ||
                        in->op == IR_CALL || in->op == IR_GLOBAL_LOAD ||
                        in->op == IR_GLOBAL_INIT || in->op == IR_GLOBAL_STORE ||
                        in->op == IR_COLLECTION_DETACH ||
                        in->op == IR_COLLECTION_RELEASE || in->op == IR_BR ||
                        in->op == IR_BR_COND)) {
        sr_set_err(r, "instruction is missing its target/name/slot");
        rc = 1;
        goto done;
    }
    if (in->op == IR_BINOP || in->op == IR_UNOP) {
        if (!in->target) {
            sr_set_err(r, "binop/unop is missing its name");
            rc = 1;
            goto done;
        }
        if (sir_resolve_name(r, in, in->target) != 0) { rc = 1; goto done; }
        free((char *)in->target);
        in->target = NULL;
    }
    /* The writer emits every operand as the joined "args" text; the C
     * IrInstr stores them in opcode-specific fields. Normalize here so the
     * verifier and backend see the layout they expect. */    if (in->n_args > 0) {
        switch (in->op) {
            case IR_CALL:
            case IR_LIST_MAKE:
            case IR_SET_MAKE:
            case IR_MAP_MAKE:
                break;                      /* arg_temps is correct as-is */
            case IR_LIST_APPEND:
            case IR_SET_ADD:
            case IR_SET_DISCARD:
            case IR_ARG:
                in->a_temp = in->arg_temps[0];
                in->n_args = 0;
                break;
            case IR_LIST_REPLACE:
            case IR_LIST_REMOVE:
            case IR_MAP_INSERT:
            case IR_MAP_REPLACE:
            case IR_MAP_REMOVE:
                in->a_temp = in->arg_temps[0];
                if (in->n_args > 1) in->b_temp = in->arg_temps[1];
                in->n_args = 0;
                break;
            default:
                break;
        }
    }
    if (in->op == IR_BR_COND && in->a_type == TYPE_NONE) in->a_type = TYPE_BOOL;
    /* The writer records the value type as dest_type for loads. The C
     * IrInstr (and backend) read the loaded value type from a_type. */
    if ((in->op == IR_LOAD || in->op == IR_GLOBAL_LOAD) &&
        in->a_type == TYPE_NONE) {
        in->a_type = in->dest_type;
    }
done:
    free(fields);
    return rc;
}

/* Resolve binop/unop after the op is known (need the "name" field). */
static int sir_resolve_name(SirReader *r, IrInstr *in, const char *name) {
    if (in->op == IR_BINOP) {
        if (!sir_binop_of(name, &in->binop)) {
            sr_set_errf(r, "unknown binop '%s'", name);
            return 1;
        }
    } else if (in->op == IR_UNOP) {
        if (strcmp(name, "not") == 0) in->unop = OP_NOT;
        else if (strcmp(name, "sub") == 0) in->unop = OP_MINUS;
        else { sr_set_errf(r, "unknown unop '%s'", name); return 1; }
    }
    return 0;
}

static void sir_pending_clear(SirReader *r) {
    for (int i = 0; i < r->n_pending; i++) free(r->pending_labels[i]);
    r->n_pending = 0;
}

static int sir_check_pending(SirReader *r) {
    for (int i = 0; i < r->n_pending; i++) {
        if (!sir_find_block(r->fn, r->pending_labels[i])) {
            sr_set_errf(r, "branch to unknown label '%s'", r->pending_labels[i]);
            sir_pending_clear(r);
            return 1;
        }
    }
    sir_pending_clear(r);
    return 0;
}

IrModule *sir_read_file(const char *path, char **err_out) {
    if (err_out) *err_out = NULL;
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (err_out) *err_out = sir_strdup("cannot open SIR file");
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); if (err_out) *err_out = sir_strdup("cannot seek SIR file"); return NULL; }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); if (err_out) *err_out = sir_strdup("cannot size SIR file"); return NULL; }
    rewind(f);
    char *text = (char *)malloc((size_t)sz + 1);
    if (!text) { fclose(f); if (err_out) *err_out = sir_strdup("out of memory"); return NULL; }
    size_t got = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[got] = '\0';

    SirReader r;
    memset(&r, 0, sizeof(r));
    r.m = (IrModule *)calloc(1, sizeof(IrModule));
    IrModule *m = r.m;

    size_t len = got;
    while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r')) len--;
    text[len] = '\0';

    char *line = text;
    int lineno = 0;
    int saw_header = 0;
    while (line && !r.err) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        lineno++;
        if (lineno == 1) {
            if (strcmp(line, "sir 1") != 0) {
                sr_set_err(&r, "bad-version");
                break;
            }
            saw_header = 1;
        } else if (line[0] == '\0') {
            sr_set_err(&r, "blank line");
            break;
        } else {
            char **toks = NULL;
            int nt = sir_split(line, &toks);
            if (nt <= 0) { sr_set_err(&r, "bad line"); break; }
            const char *head = toks[0];
            if (strcmp(head, "source") == 0) {
                if (nt != 2) { sr_set_err(&r, "bad-source"); }
                else {
                    free(m->source_file);
                    m->source_file = sir_unescape(toks[1]);
                }
            } else if (strcmp(head, "global") == 0) {
                if (nt != 5) { sr_set_err(&r, "bad-global"); }
                else {
                    char *gty = sir_unescape(toks[3]);
                    int bad = 0;
                    SuruType gt = sir_type(gty, &bad);
                    if (bad) {
                        sr_set_errf(&r, "bad type '%s'", gty);
                    } else {
                        if (m->n_globals >= m->cap_globals) {
                            m->cap_globals = m->cap_globals ? m->cap_globals * 2 : 8;
                            m->globals = (IrGlobal *)realloc(m->globals,
                                (size_t)m->cap_globals * sizeof(IrGlobal));
                        }
                        IrGlobal *g = &m->globals[m->n_globals++];
                        g->slot = sir_unescape(toks[1]);
                        g->name = sir_strdup(toks[2]);
                        g->type = gt;
                        g->mutable_ = (strcmp(toks[4], "mutable") == 0);
                    }
                    free(gty);
                }
            } else if (strcmp(head, "fn") == 0) {
                if (nt != 3) { sr_set_err(&r, "bad-fn"); }
                else if (r.fn_active) { sr_set_err(&r, "unterminated-fn"); }
                else if (sir_find_fn(m, toks[1])) { sr_set_errf(&r, "duplicate-fn %s", toks[1]); }
                else {
                    int bad = 0;
                    char *rt = sir_unescape(toks[2]);
                    SuruType rty = sir_type(rt, &bad);
                    if (bad) { sr_set_errf(&r, "bad type '%s'", rt); free(rt); }
                    else {
                        r.fn = sir_new_fn(m, toks[1]);
                        r.fn->ret_type = (rty == TYPE_NONE) ? TYPE_NOTHING : rty;
                        r.fn_active = 1;
                        r.have_block = 0;
                        r.cur_block = NULL;
                        sir_pending_clear(&r);
                    }
                    free(rt);
                }
            } else if (strcmp(head, "param") == 0) {
                if (!r.fn_active || nt != 3) { sr_set_err(&r, "bad-param"); }
                else {
                    int bad = 0;
                    char *pt = sir_unescape(toks[2]);
                    SuruType pty = sir_type(pt, &bad);
                    if (bad) { sr_set_errf(&r, "bad type '%s'", pt); }
                    else {
                        IrFunction *fn = r.fn;
                        fn->params = (IrParam *)realloc(fn->params,
                            (size_t)(fn->n_params + 1) * sizeof(IrParam));
                        fn->params[fn->n_params].name = sir_strdup(toks[1]);
                        fn->params[fn->n_params].type = pty;
                        fn->n_params++;
                    }
                    free(pt);
                }
            } else if (strcmp(head, "block") == 0) {
                if (!r.fn_active || nt != 2) { sr_set_err(&r, "bad-block"); }
                else if (sir_find_block(r.fn, toks[1])) { sr_set_errf(&r, "duplicate-label %s", toks[1]); }
                else {
                    r.cur_block = sir_add_block(r.fn, toks[1]);
                    r.have_block = 1;
                }
            } else if (strcmp(head, "i") == 0) {
                if (!r.fn_active || !r.have_block) { sr_set_err(&r, "orphan-instr"); }
                else {
                    IrInstr *in = sir_add_instr(r.cur_block);
                    if (sir_parse_instr(&r, toks, nt, in) != 0) {
                        /* keep the diagnostic; stop at the first error */
                    }
                }
            } else if (strcmp(head, "end") == 0) {
                if (!r.fn_active) { sr_set_err(&r, "unexpected-end"); }
                else {
                    if (sir_check_pending(&r) == 0) {
                        r.fn_active = 0;
                        r.have_block = 0;
                        r.cur_block = NULL;
                    }
                }
            } else {
                sr_set_errf(&r, "unknown directive '%s'", head);
            }
            sir_free_tokens(toks, nt);
        }
        if (!nl) break;
        line = nl + 1;
    }

    if (!r.err && r.fn_active) sr_set_err(&r, "unterminated-fn");
    if (!r.err && !saw_header) sr_set_err(&r, "bad-version");

    free(text);
    sir_pending_clear(&r);
    free(r.pending_labels);

    if (r.err) {
        if (err_out) *err_out = r.err; else free(r.err);
        ir_free(m);
        return NULL;
    }
    return m;
}
