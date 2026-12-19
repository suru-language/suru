#ifndef SURU_SIR_H
#define SURU_SIR_H

#include "suru/ir.h"

/*
 * SIR 1 — SURU IR interchange format (see docs/ir/sir-interchange-1.md).
 *
 * A line-oriented, field-oriented text format that carries a whole IR module
 * through the C verifier, optimizer, and backend without the C front end.
 */

/* Parse SIR 1 text from `path` into a module.
 * Returns the module, or NULL on failure with a message in *err_out
 * (malloc'ed; caller frees). */
IrModule *sir_read_file(const char *path, char **err_out);

/* Serialize a module as SIR 1 text to `out` (must be open for writing).
 * Returns 0 on success, 1 on failure with a message in *err_out. */
int sir_write_file(const IrModule *m, FILE *out, char **err_out);

#endif /* SURU_SIR_H */
