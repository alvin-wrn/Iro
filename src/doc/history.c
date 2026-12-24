#include "doc/history.h"

static VEC(Step) steps;
static int at;                  /* steps before this one can be undone; from it on, redone */
static u64 bytes;

static void drop(int i)
{
    Step *s = &steps.v[i];
    for (int k = 0; k < s->v.n; k++) {
        if (s->v.v[k].px) bytes -= TILE_PIXELS * sizeof(u32);
        free(s->v.v[k].px);
    }
    vec_free(&s->v);
    vec_remove(&steps, i);
}

void history_clear(void)
{
    while (steps.n) drop(steps.n - 1);
    at = 0;
}

/* An eighth of the memory of the device, up to 2 GB. */
static u64 limit(void)
{
    static u64 most;
    if (!most) {
        MEMORYSTATUSEX m = { .dwLength = sizeof m };
        GlobalMemoryStatusEx(&m);
        most = m.ullTotalPhys / 8;
        if (most > 1ULL << 31) most = 1ULL << 31;
    }
    return most;
}

void history_push(Step *s)
{
    while (steps.n > at) drop(steps.n - 1);
    if (!s->v.n) { vec_free(&s->v); return; }
    for (int k = 0; k < s->v.n; k++) if (s->v.v[k].px) bytes += TILE_PIXELS * sizeof(u32);
    vec_push(&steps, *s);
    memset(s, 0, sizeof *s);
    while (steps.n > 1 && (bytes > limit() || steps.n > 200)) drop(0);
    at = steps.n;
}

bool history_move(Doc *d, bool forward)
{
    if (forward ? at >= steps.n : at <= 0) return false;
    Step *s = &steps.v[forward ? at++ : --at];
    for (int i = 0; i < s->v.n; i++) {
        Saved *o = &s->v.v[i];
        Tile *t = &d->tiles[o->tile];
        AcquireSRWLockExclusive(&t->lock);
        u32 *px = t->px;
        t->px = o->px;
        InterlockedIncrement(&t->rev);
        ReleaseSRWLockExclusive(&t->lock);
        if (o->px) bytes -= TILE_PIXELS * sizeof(u32);
        if (px) bytes += TILE_PIXELS * sizeof(u32);
        o->px = px;
    }
    return true;
}

int history_undo_count(void) { return at; }
int history_redo_count(void) { return steps.n - at; }
u64 history_bytes(void) { return bytes; }
