/* From text to a tree. What is inside of something goes under it and further in, with
   spaces or tabs, as many as wanted but the same for all.

     x = 0 ... 5                     // both ends are in it; 0 ... 1 by .25
     each x                          // or: each i in 0 ... 5
         layer = Layer(`layer ${x + 1}`)
         if x > 2
             layer.opacity = 50
         layer.x = doc.width / 10    // and follows it if it changes; with doc.width! it does not

   @12 is the thing with that id. Nobody writes it: it is how formulas are kept. */
#ifndef IRO_SCRIPT_SYNTAX_H
#define IRO_SCRIPT_SYNTAX_H

#include "script/value.h"

/* why: a key of the texts, "script.<what>"; what: the part of the program, or the name, that it is about. */
typedef struct { int line, col; char why[48], what[128]; } ScriptError;

typedef enum {
    N_VALUE, N_REF, N_NAME, N_LIST, N_TEMPLATE,            /* v; v: its id; s; kids; kids */
    N_MEMBER, N_INDEX, N_CALL,                      /* a, s; a, b; a, kids */
    N_LABEL,                                        /* s = a, only among what is given to a function */
    N_NOW,                                          /* a!: only what it is now */
    N_NOT, N_MINUS, N_BINARY, N_AND, N_OR,          /* a; a; op, a, b */
    N_RANGE,                                        /* a, b, c: the step, or NULL */
    N_ASSIGN,                                       /* a, b; op: 0, or the sign before = */
    N_EACH, N_IF, N_BLOCK                           /* s, a: or NULL, b; a, b, c; kids */
} NodeKind;
typedef struct Expr Expr;
struct Expr {
    NodeKind kind;
    int line, col, op;
    Value v;
    const char *s;
    Expr *a, *b, *c;
    Expr **kid;
    int kids;
};

enum { OP_EQUAL = 256, OP_OTHER, OP_LEAST, OP_MOST };       /* == != >= <=; the others are their own character */

/* A whole program, or NULL with an error. It lives in the arena. */
Expr *script_parse(Arena *a, const char *text, ScriptError *e);
/* Only something with a value. */
Expr *script_parse_value(Arena *a, const char *text, ScriptError *e);

/* Does it go on in the next line? For whoever writes it line by line. */
bool script_opens(const char *line);

#endif
