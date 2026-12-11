#ifndef SURU_OPTIMIZER_H
#define SURU_OPTIMIZER_H

#include "suru/ir.h"

/*
 * SURU IR optimizer (0.2, Milestone 5).
 *
 * level: 0 = no optional passes; 1 = conservative pass pipeline
 * (constant folding, local constant propagation, dead code elimination,
 * constant branch simplification, unreachable block removal, jump
 * threading). See docs/compiler/optimizer.md.
 *
 * Returns 1 on success (module possibly rewritten in place), 0 on failure
 * (message in *err_out, malloc'ed).
 */
int optimizer_run(IrModule *m, int level, char **err_out);

#endif /* SURU_OPTIMIZER_H */
