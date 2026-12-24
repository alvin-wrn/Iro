#include "doc/paint.h"
#include "doc/history.h"
#include "jobs/jobs.h"

typedef enum { OP_OPEN, OP_BEGIN, OP_TO, OP_DAB, OP_END, OP_UNDO, OP_REDO, OP_FILTER } Kind;
typedef struct { Kind kind; Brush brush; float x, y, size, alpha; Doc *doc; PaintFilter fn; void *user; } Op;
typedef struct { float x, y, r, alpha; } Dab;

/* A tile the stroke has touched: how covered it is so far, and what was under it.
   The result is always worked out from both, so a stroke never adds to itself
   beyond its opacity. */
typedef struct { int tile; u16 *cover; u32 *before; bool had; } Touched;

static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE wake = CONDITION_VARIABLE_INIT, idle = CONDITION_VARIABLE_INIT;
static VEC(Op) queue;
static bool stopping, busy;
static void *thread;
static void (*on_change)(void);
static volatile LONG told, undo_n, redo_n;

/* paint thread only */
static Doc *doc;
static Brush brush;
static bool stroking, has_last;
static float last_x, last_y, rest;
static VEC(Touched) touched;
static VEC(Dab) dabs;

static void push(Op op)
{
    AcquireSRWLockExclusive(&lock);
    vec_push(&queue, op);
    ReleaseSRWLockExclusive(&lock);
    WakeConditionVariable(&wake);
}

static void tell(void *arg)
{
    (void)arg;
    InterlockedExchange(&told, 0);
    on_change();
}

static void notify(void)
{
    InterlockedExchange(&undo_n, history_undo_count());
    InterlockedExchange(&redo_n, history_redo_count());
    if (!InterlockedExchange(&told, 1)) jobs_to_ui(tell, NULL);
}

/* ---- strokes ---- */

static u32 mix_pixel(u32 base, u32 color, u32 k, bool erase)
{
    /* k of 65535 */
    u32 inv = 65535 - k, out = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        u32 v = (base >> sh & 255) * inv + (erase ? 0 : (color >> sh & 255) * k);
        out |= (v + 32767) / 65535 << sh;
    }
    return out;
}

static void stamp(Touched *t, const Dab *d, int ox, int oy, int box[4])
{
    float r = fmax2(d->r, .5f), inner = fmin2(r * brush.hardness, r - .5f), outer = r + .5f, soft = 1 / (outer - inner);
    int x0 = imax(0, (int)floorf(d->x - outer) - ox), x1 = imin(TILE, (int)ceilf(d->x + outer) - ox);
    int y0 = imax(0, (int)floorf(d->y - outer) - oy), y1 = imin(TILE, (int)ceilf(d->y + outer) - oy);
    if (x0 >= x1 || y0 >= y1) return;
    for (int y = y0; y < y1; y++) {
        float dy = (float)(y + oy) + .5f - d->y;
        u16 *row = t->cover + y * TILE;
        for (int x = x0; x < x1; x++) {
            float dx = (float)(x + ox) + .5f - d->x, dist = sqrtf(dx * dx + dy * dy);
            float k = fclamp((outer - dist) * soft, 0, 1);
            k = k * k * (3 - 2 * k) * d->alpha;
            float c = (float)row[x];
            row[x] = (u16)(c + (65535 - c) * k + .5f);
        }
    }
    box[0] = imin(box[0], x0); box[1] = imin(box[1], y0);
    box[2] = imax(box[2], x1); box[3] = imax(box[3], y1);
}

static void work_tile(int i, void *ctx)
{
    (void)ctx;
    Touched *t = &touched.v[i];
    int tx = t->tile % doc->tw, ty = t->tile / doc->tw, box[4] = { TILE, TILE, 0, 0 };
    if (!t->cover) return;
    for (int k = 0; k < dabs.n; k++) stamp(t, &dabs.v[k], tx * TILE, ty * TILE, box);
    /* past the edge of the picture there is nothing to paint */
    box[2] = imin(box[2], doc->w - tx * TILE);
    box[3] = imin(box[3], doc->h - ty * TILE);
    if (box[0] >= box[2] || box[1] >= box[3]) return;
    Tile *tile = &doc->tiles[t->tile];
    u32 opacity = (u32)(brush.opacity * 65535 + .5f);
    AcquireSRWLockExclusive(&tile->lock);
    if (tile->px || (tile->px = tile_alloc(doc->paper)) != NULL) {
        for (int y = box[1]; y < box[3]; y++) {
            const u16 *c = t->cover + y * TILE;
            for (int x = box[0]; x < box[2]; x++) {
                if (!c[x]) continue;
                u32 base = t->before ? t->before[y * TILE + x] : doc->paper;
                tile->px[y * TILE + x] = mix_pixel(base, brush.color, (u32)((u64)c[x] * opacity / 65535), brush.erase);
            }
        }
        tile_make_levels(tile->px);
        InterlockedIncrement(&tile->rev);
    }
    ReleaseSRWLockExclusive(&tile->lock);
}

static void touch(int tile)
{
    for (int i = 0; i < touched.n; i++) if (touched.v[i].tile == tile) return;
    Touched t = { tile, calloc(TILE * TILE, sizeof(u16)), NULL, false };
    const u32 *px = doc->tiles[tile].px;        /* only this thread writes it */
    if (px && t.cover) {
        t.before = malloc(TILE_PIXELS * sizeof *px);
        if (t.before) memcpy(t.before, px, TILE_PIXELS * sizeof *px);
        else { free(t.cover); t.cover = NULL; } /* without a copy there is no undo: leave it alone */
    }
    if (t.cover) vec_push(&touched, t);
}

static void flush_dabs(void)
{
    if (!dabs.n || !doc) { dabs.n = 0; return; }
    for (int i = 0; i < dabs.n; i++) {
        const Dab *d = &dabs.v[i];
        float r = d->r + 1;
        int x0 = imax(0, (int)floorf((d->x - r) / TILE)), x1 = imin(doc->tw - 1, (int)floorf((d->x + r) / TILE));
        int y0 = imax(0, (int)floorf((d->y - r) / TILE)), y1 = imin(doc->th - 1, (int)floorf((d->y + r) / TILE));
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) touch(y * doc->tw + x);
    }
    jobs_for(touched.n, work_tile, NULL);
    dabs.n = 0;
    notify();
}

static void dab(float x, float y, float r, float alpha)
{
    vec_push(&dabs, ((Dab){ x, y, r, alpha }));
    if (dabs.n >= 64) flush_dabs();             /* so that a long line is seen growing */
}

static void line_to(float x, float y)
{
    float r = brush.size / 2, step = fmax2(.5f, brush.size * brush.spacing);
    if (!has_last) { dab(x, y, r, brush.flow); rest = 0; }
    else {
        float dx = x - last_x, dy = y - last_y, len = hypotf(dx, dy), t = step - rest;
        for (; t <= len; t += step) dab(last_x + dx * t / len, last_y + dy * t / len, r, brush.flow);
        rest = len - (t - step);
    }
    last_x = x;
    last_y = y;
    has_last = true;
}

static void end_stroke(void)
{
    if (!stroking) return;
    flush_dabs();
    Step s = { 0 };
    for (int i = 0; i < touched.n; i++) {
        vec_push(&s.v, ((Saved){ touched.v[i].tile, touched.v[i].before }));
        free(touched.v[i].cover);
    }
    touched.n = 0;
    history_push(&s);
    stroking = false;
    notify();
}

/* ---- filters ---- */

typedef struct { const Op *op; Saved *saved; } FilterRun;

static void filter_tile(int i, void *ctx)
{
    FilterRun *f = ctx;
    Tile *t = &doc->tiles[i];
    int x = i % doc->tw * TILE, y = i / doc->tw * TILE;
    u32 *px = t->px ? malloc(TILE_PIXELS * sizeof *px) : tile_alloc(doc->paper);
    f->saved[i].tile = -1;
    if (!px) return;
    if (t->px) memcpy(px, t->px, TILE_PIXELS * sizeof *px);
    f->op->fn(px, TILE, x, y, imin(TILE, doc->w - x), imin(TILE, doc->h - y), f->op->user);
    tile_make_levels(px);
    AcquireSRWLockExclusive(&t->lock);
    f->saved[i] = (Saved){ i, t->px };
    t->px = px;
    InterlockedIncrement(&t->rev);
    ReleaseSRWLockExclusive(&t->lock);
}

static void run_filter(const Op *op)
{
    int n = doc->tw * doc->th;
    FilterRun f = { op, mem_alloc((size_t)n * sizeof(Saved)) };
    jobs_for(n, filter_tile, &f);
    Step s = { 0 };
    for (int i = 0; i < n; i++) if (f.saved[i].tile >= 0) vec_push(&s.v, f.saved[i]);
    mem_free(f.saved);
    history_push(&s);
    notify();
}

/* ---- the thread ---- */

typedef struct { Doc *now, *old; } Swap;

static void swapped(void *arg)
{
    Swap *s = arg;
    doc_set_current(s->now);
    doc_free(s->old);
    mem_free(s);
    on_change();
}

static void run(const Op *op)
{
    switch (op->kind) {
    case OP_OPEN: {
        Swap *s = mem_alloc(sizeof *s);
        end_stroke();
        history_clear();
        s->old = doc;
        s->now = doc = op->doc;
        notify();
        jobs_to_ui(swapped, s);
        break;
    }
    case OP_BEGIN:
        end_stroke();
        brush = op->brush;
        stroking = doc != NULL;
        has_last = false;
        break;
    case OP_TO: if (stroking) line_to(op->x, op->y); break;
    case OP_DAB: if (stroking) dab(op->x, op->y, op->size / 2, op->alpha); break;
    case OP_END: end_stroke(); break;
    case OP_UNDO: case OP_REDO:
        end_stroke();
        if (doc && history_move(doc, op->kind == OP_REDO)) notify();
        break;
    case OP_FILTER:
        end_stroke();
        if (doc) run_filter(op);
        break;
    }
}

static void loop(void *arg)
{
    (void)arg;
    VEC(Op) mine = { 0 };
    for (;;) {
        AcquireSRWLockExclusive(&lock);
        busy = false;
        if (!queue.n) WakeAllConditionVariable(&idle);
        while (!queue.n && !stopping) SleepConditionVariableSRW(&wake, &lock, INFINITE, 0);
        if (stopping && !queue.n) { ReleaseSRWLockExclusive(&lock); break; }
        busy = true;
        mine.n = 0;
        for (int i = 0; i < queue.n; i++) vec_push(&mine, queue.v[i]);
        queue.n = 0;
        ReleaseSRWLockExclusive(&lock);
        for (int i = 0; i < mine.n; i++) run(&mine.v[i]);
        flush_dabs();
    }
    vec_free(&mine);
    end_stroke();
    history_clear();
}

void paint_start(void (*changed)(void))
{
    on_change = changed;
    stopping = false;
    thread = thread_start("Paint", loop, NULL);
}

void paint_stop(void)
{
    AcquireSRWLockExclusive(&lock);
    stopping = true;
    ReleaseSRWLockExclusive(&lock);
    WakeConditionVariable(&wake);
    thread_join(thread);
    thread = NULL;
}

void paint_open(Doc *d) { push((Op){ .kind = OP_OPEN, .doc = d }); }
void paint_begin(const Brush *b) { push((Op){ .kind = OP_BEGIN, .brush = *b }); }
void paint_to(float x, float y) { push((Op){ .kind = OP_TO, .x = x, .y = y }); }
void paint_dab(float x, float y, float size, float a) { push((Op){ .kind = OP_DAB, .x = x, .y = y, .size = size, .alpha = a }); }
void paint_end(void) { push((Op){ .kind = OP_END }); }
void paint_undo(void) { push((Op){ .kind = OP_UNDO }); }
void paint_redo(void) { push((Op){ .kind = OP_REDO }); }
bool paint_can_undo(void) { return undo_n > 0; }
bool paint_can_redo(void) { return redo_n > 0; }
void paint_filter(PaintFilter fn, void *user) { push((Op){ .kind = OP_FILTER, .fn = fn, .user = user }); }
u64 paint_history_bytes(void) { return history_bytes(); }

void paint_wait(void)
{
    AcquireSRWLockExclusive(&lock);
    while (queue.n || busy) SleepConditionVariableSRW(&idle, &lock, INFINITE, 0);
    ReleaseSRWLockExclusive(&lock);
}
