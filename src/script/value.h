/* The values of the language of Iro. Texts and lists live as long as the arena they were made in. */
#ifndef IRO_SCRIPT_VALUE_H
#define IRO_SCRIPT_VALUE_H

#include "core/base.h"

typedef enum { V_NONE, V_BOOL, V_NUMBER, V_TEXT, V_COLOR, V_RANGE, V_LIST, V_THING, V_FUNCTION } ValueKind;
typedef struct ValueList ValueList;
/* Something of whoever the program is run for: a layer, the document... Only its host knows what these say. */
typedef struct { int kind; u32 id, sub; } Thing;
struct Expr;
/* live: how it was got from things that may change, or NULL when it depends on nothing. Whoever keeps it can work it out again. */
typedef struct {
    ValueKind kind;
    const struct Expr *live;
    const char *label;                  /* only of what is given to a function: paint(points, size = 20) */
    union {
        bool on;
        double n;
        const char *s;
        u32 color;                      /* 0xFFRRGGBB */
        struct { double from, to, by; } range;
        ValueList *list;
        Thing thing;
        const char *name;               /* of a function */
    } as;
} Value;
struct ValueList { int n, cap; Value *v; Arena *arena; };

static inline Value v_none(void) { return (Value){ .kind = V_NONE }; }
static inline Value v_bool(bool on) { return (Value){ .kind = V_BOOL, .as.on = on }; }
static inline Value v_number(double n) { return (Value){ .kind = V_NUMBER, .as.n = n }; }
static inline Value v_color(u32 rgb) { return (Value){ .kind = V_COLOR, .as.color = 0xFF000000u | rgb }; }
static inline Value v_thing(int kind, u32 id, u32 sub) { return (Value){ .kind = V_THING, .as.thing = { kind, id, sub } }; }
Value v_text(Arena *a, const char *s);              /* a copy */
Value v_list(Arena *a);
void v_push(Value *list, Value v);
bool v_same(const Value *a, const Value *b);
bool v_true(const Value *v);                        /* none, false, 0 and "" are not */
Value v_copy(Arena *a, Value v);                    /* all of it, to be in another one */

/* How many a range goes through, and the one in that place. Both ends are in it. */
double range_count(const Value *r);
double range_at(const Value *r, double i);

#endif
