/* What every program can use: mathematics, and colours. */
#ifndef IRO_SCRIPT_BUILTIN_H
#define IRO_SCRIPT_BUILTIN_H

#include "script/script.h"

bool builtin_is(const char *name);
bool builtin_call(Script *s, const char *name, const Value *arg, int n, Value *out);
bool builtin_operate(Script *s, int op, const Value *a, const Value *b, Value *out);
/* Of a colour, a text, a list or a range. */
bool builtin_get(Script *s, const Value *v, const char *name, Value *out);
bool builtin_color_set(Script *s, u32 *color, const char *name, const Value *v);

#endif
