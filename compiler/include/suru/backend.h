#ifndef SURU_BACKEND_H
#define SURU_BACKEND_H

#include "suru/ir.h"
#include <stddef.h>

/*
 * LLVM backend interface (Milestone 6).
 *
 * The rest of the compiler never includes LLVM headers; all LLVM usage is
 * confined to backend.c so another backend can replace this module.
 *
 * backend_emit_object compiles a verified IR module to a native object file
 * for the host triple (Linux x86-64 for 0.1). Returns 0 on success.
 * On failure, writes a diagnostic into err_buf.
 */

/* Runtime function names used by generated code (defined in runtime/). */
#define SURU_RT_SHOW_INT   "suru_show_int"
#define SURU_RT_SHOW_TEXT  "suru_show_text"
#define SURU_RT_SHOW_BOOL  "suru_show_bool"

int backend_emit_object(const IrModule *m, const char *object_path,
                        char *err_buf, size_t err_cap);

#endif /* SURU_BACKEND_H */
