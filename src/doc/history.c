#include "doc/history.h"
#include "doc/ink.h"

#define MOST_STEPS 200

typedef struct {
    Project *project;           /* or NULL, and then: */
    u32 canvas;
    Store *store;
    SavedVec v;
    InkLog *ink;                /* that of the store on the other side */
    u32 gesture;
    u64 bytes;
} Step;

static VEC(Step) steps;
static int at;                  /* steps before this one can be undone; from it on, redone */
static u64 bytes;

static void drop(int i)
{
    Step *s = &steps.v[i];
    for (int k = 0; k < s->v.n; k++) block_free(s->v.v[k].block);
    vec_free(&s->v);
    ink_free(s->ink);
    store_free(s->store);
    project_free(s->project);
    bytes -= s->bytes;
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

static void push(Step s)
{
    while (steps.n > at) drop(steps.n - 1);
    bytes += s.bytes;
    vec_push(&steps, s);
    while (steps.n > 1 && (bytes > limit() || steps.n > MOST_STEPS)) drop(0);
    at = steps.n;
}

static u64 weight(const SavedVec *v)
{
    u64 n = 0;
    for (int i = 0; i < v->n; i++) n += v->v[i].block ? sizeof(Block) : 0;
    return n;
}

void history_push_blocks(u32 canvas, Store *store, SavedVec *v, InkLog *ink)
{
    if (!v->n) { vec_free(v); ink_free(ink); return; }
    Step s = { .canvas = canvas, .store = store_ref(store), .ink = ink, .bytes = weight(v) };
    s.v = *v;
    push(s);
    memset(v, 0, sizeof *v);
}

static bool holds(const Project *p, const Store *s)
{
    for (int i = 0; i < p->canvas.n; i++)
        for (int k = 0; k < p->canvas.v[i]->layer.n; k++) if (p->canvas.v[i]->layer.v[k].store == s || p->canvas.v[i]->layer.v[k].shown == s) return true;
    return false;
}

void history_push_project(Project *before, const Project *now, u32 gesture)
{
    Step s = { .project = before, .gesture = gesture };
    for (int i = 0; i < before->canvas.n; i++) {
        const Canvas *c = before->canvas.v[i];
        if (project_find(now, c->id) >= 0 && now->canvas.v[project_find(now, c->id)] == c) continue;
        for (int k = 0; k < c->layer.n; k++) {
            const Layer *l = &c->layer.v[k];
            if (!holds(now, l->store)) s.bytes += store_bytes(l->store);
            if (l->shown && !holds(now, l->shown)) s.bytes += store_bytes(l->shown);
            s.bytes += cover_bytes(l->mask);
        }
        s.bytes += cover_bytes(c->selected);
    }
    push(s);
}

const Project *history_base(u32 gesture)
{
    return gesture && at > 0 && at == steps.n && steps.v[at - 1].gesture == gesture ? steps.v[at - 1].project : NULL;
}

bool history_move(Project **now, bool forward, HistoryMoved moved)
{
    if (forward ? at >= steps.n : at <= 0) return false;
    Step *s = &steps.v[forward ? at++ : --at];
    s->gesture = 0;
    if (s->project) {
        Project *p = *now;
        *now = s->project;
        s->project = p;
        return true;
    }
    bytes -= s->bytes;
    for (int i = 0; i < s->v.n; i++) {
        Saved *o = &s->v.v[i];
        Block **to = &s->store->at[store_index(s->store, o->tx, o->ty)], *b = *to;
        *to = o->block;
        o->block = b;
        moved(s->canvas, s->store, o->tx, o->ty);
    }
    InkLog *ink = s->store->ink;
    s->store->ink = s->ink;
    s->ink = ink;
    bytes += s->bytes = weight(&s->v);
    return true;
}

int history_undo_count(void) { return at; }
int history_redo_count(void) { return steps.n - at; }
u64 history_bytes(void) { return bytes; }
