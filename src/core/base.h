/* Types, allocation, growable arrays and rectangles used everywhere. */
#ifndef IRO_CORE_BASE_H
#define IRO_CORE_BASE_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

#define IRO_PI 3.14159265358979323846f
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int iclamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float fmin2(float a, float b) { return a < b ? a : b; }
static inline float fmax2(float a, float b) { return a > b ? a : b; }
static inline float fclamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Allocation never returns NULL: running out of memory for the interface is
   not something the program can recover from. Pixel storage checks by itself. */
void *mem_alloc(size_t n);      /* zeroed */
void *mem_realloc(void *p, size_t n);
void mem_free(void *p);
char *mem_strdup(const char *s);

#define VEC(T) struct { T *v; int n, cap; }
void *vec_reserve_(void *v, int *cap, int need, size_t item);
#define vec_reserve(a, need) ((a)->v = vec_reserve_((a)->v, &(a)->cap, (need), sizeof *(a)->v))
#define vec_push(a, x) (vec_reserve(a, (a)->n + 1), (a)->v[(a)->n++] = (x))
#define vec_free(a) (mem_free((a)->v), (a)->v = NULL, (a)->n = (a)->cap = 0)
#define vec_remove(a, i)                                                                  \
    (memmove(&(a)->v[i], &(a)->v[(i) + 1], (size_t)((a)->n - (i) - 1) * sizeof *(a)->v), \
     (a)->n--)
#define vec_insert(a, i, x)                                                               \
    (vec_reserve(a, (a)->n + 1),                                                          \
     memmove(&(a)->v[(i) + 1], &(a)->v[i], (size_t)((a)->n - (i)) * sizeof *(a)->v),     \
     (a)->v[i] = (x), (a)->n++)

/* A bump allocator for things that are released together. */
typedef struct ArenaBlock ArenaBlock;
typedef struct { ArenaBlock *head; } Arena;
void *arena_alloc(Arena *a, size_t n);
void arena_free(Arena *a);

typedef struct { float x0, y0, x1, y1; } Rect;

static inline Rect rect(float x, float y, float w, float h) { return (Rect){ x, y, x + w, y + h }; }
static inline float rect_w(Rect r) { return r.x1 - r.x0; }
static inline float rect_h(Rect r) { return r.y1 - r.y0; }
static inline bool rect_has(Rect r, float x, float y) { return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1; }
static inline bool rect_empty(Rect r) { return r.x1 <= r.x0 || r.y1 <= r.y0; }
static inline Rect rect_inset(Rect r, float d) { return (Rect){ r.x0 + d, r.y0 + d, r.x1 - d, r.y1 - d }; }
static inline Rect rect_and(Rect a, Rect b)
{
    return (Rect){ fmax2(a.x0, b.x0), fmax2(a.y0, b.y0), fmin2(a.x1, b.x1), fmin2(a.y1, b.y1) };
}
static inline Rect rect_or(Rect a, Rect b)
{
    if (rect_empty(a)) return b;
    if (rect_empty(b)) return a;
    return (Rect){ fmin2(a.x0, b.x0), fmin2(a.y0, b.y0), fmax2(a.x1, b.x1), fmax2(a.y1, b.y1) };
}
static inline Rect rect_round(Rect r)
{
    return (Rect){ floorf(r.x0 + .5f), floorf(r.y0 + .5f), floorf(r.x1 + .5f), floorf(r.y1 + .5f) };
}

/* Cut a strip from one side of *r and return it. */
static inline Rect cut_top(Rect *r, float h) { Rect c = *r; c.y1 = r->y0 = fmin2(r->y0 + h, r->y1); return c; }
static inline Rect cut_bottom(Rect *r, float h) { Rect c = *r; c.y0 = r->y1 = fmax2(r->y1 - h, r->y0); return c; }
static inline Rect cut_left(Rect *r, float w) { Rect c = *r; c.x1 = r->x0 = fmin2(r->x0 + w, r->x1); return c; }
static inline Rect cut_right(Rect *r, float w) { Rect c = *r; c.x0 = r->x1 = fmax2(r->x1 - w, r->x0); return c; }

#endif
