#ifndef SURU_RUNTIME_H
#define SURU_RUNTIME_H

/* Runtime primitives called by generated code for `show`. */

void suru_show_int(long long value);
void suru_show_text(const char *value);
void suru_show_bool(int value);

#endif /* SURU_RUNTIME_H */
