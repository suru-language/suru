/* SURU 0.15 allocation boundary helper. The strict bounded runtime uses
 * caller/stack storage directly; this file provides the test allocation
 * guard symbols compiled into the bounded archive when allocation wrapping
 * is enabled by the link script (-Wl,--wrap=malloc etc), with no heap usage
 * of its own. */
#include "bounded_runtime.h"
