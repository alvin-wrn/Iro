#include "core/base.h"

static void out_of_memory(void)
{
    fputs("Iro: out of memory\n", stderr);
    abort();
}

void *mem_alloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p) out_of_memory();
    return p;
}

void *mem_realloc(void *p, size_t n)
{
    p = realloc(p, n ? n : 1);
    if (!p) out_of_memory();
    return p;
}

void mem_free(void *p) { free(p); }

char *mem_strdup(const char *s)
{
    size_t n = strlen(s ? s : "") + 1;
    char *d = mem_alloc(n);
    if (s) memcpy(d, s, n);
    return d;
}

void *vec_reserve_(void *v, int *cap, int need, size_t item)
{
    if (need <= *cap) return v;
    int c = *cap ? *cap : 8;
    while (c < need) c *= 2;
    *cap = c;
    return mem_realloc(v, (size_t)c * item);
}

struct ArenaBlock { ArenaBlock *next; size_t used, size; };

void *arena_alloc(Arena *a, size_t n)
{
    n = (n + 15) & ~(size_t)15;
    if (!a->head || a->head->used + n > a->head->size) {
        size_t size = n > 16384 ? n : 16384;
        ArenaBlock *b = mem_alloc(sizeof *b + 16 + size);
        b->next = a->head;
        b->size = size;
        a->head = b;
    }
    u8 *base = (u8 *)(((uintptr_t)(a->head + 1) + 15) & ~(uintptr_t)15);
    void *p = base + a->head->used;
    a->head->used += n;
    return p;
}

void arena_free(Arena *a)
{
    for (ArenaBlock *b = a->head, *next; b; b = next) {
        next = b->next;
        mem_free(b);
    }
    a->head = NULL;
}
