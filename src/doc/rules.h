/* What a project knows of formulas: the variables that something in it follows, and the
   properties that are worked out. Here they are only text; script/ knows what it says, and
   keeps the values right after each change. Nobody changes one that is in a project. */
#ifndef IRO_DOC_RULES_H
#define IRO_DOC_RULES_H

#include "core/base.h"

typedef struct { u32 id; char name[64]; char *formula; } Param;
/* id: the thing it is of. value and came: for sizes, what it was worth the last time and what came out of
   it, that may be a pixel more: pixels are not scaled again for that. NAN when they are not known. */
typedef struct { u32 id; char prop[32]; char *formula; double value, came; } Bind;
typedef struct {
    volatile long refs;
    VEC(Param) param;
    VEC(Bind) bind;
} Rules;

Rules *rules_new(const Rules *like);            /* a copy to be changed; NULL: empty */
Rules *rules_ref(Rules *r);                     /* both accept NULL */
void rules_free(Rules *r);
int rules_param(const Rules *r, u32 id);        /* -1 when it is not there, also with NULL */
int rules_named(const Rules *r, const char *name);
int rules_bind(const Rules *r, u32 id, const char *prop);
/* formula: NULL, it goes. */
void rules_put_param(Rules *r, u32 id, const char *name, const char *formula);
void rules_put_bind(Rules *r, u32 id, const char *prop, const char *formula);

#endif
