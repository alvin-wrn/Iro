/* The paint thread and its queue. */
#include "doc/dress.h"
#include "doc/edit.h"
#include "doc/live.h"
#include "doc/paint_internal.h"
#include "doc/part.h"
#include "jobs/jobs.h"

typedef enum { OP_OPEN, OP_BEGIN, OP_TO, OP_DAB, OP_END, OP_UNDO, OP_REDO, OP_FILTER, OP_EDIT, OP_SHOW, OP_BOUNDS, OP_FREEZE } Kind;
typedef struct {
    Kind kind;
    float x, y, size, alpha;
    Brush brush;
    Project *project;
    PaintFilter filter;
    void (*bounds)(u32, const int *);
    void (*freeze)(Project *, void *);
    void *user;
    Edit *edit;
    u32 ticket;
} Op;

static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE wake = CONDITION_VARIABLE_INIT, idle = CONDITION_VARIABLE_INIT;
static VEC(Op) queue;
static bool stopping, busy;
static u32 asked, landed;       /* the last ticket given, and the last one the interface has seen the end of */
static bool awaited;
static void *thread;
static PaintEvents events;
static volatile LONG told, undo_n, redo_n, changes, showing;

Project *work;

static void push(Op op)
{
    AcquireSRWLockExclusive(&lock);
    op.ticket = ++asked;
    vec_push(&queue, op);
    ReleaseSRWLockExclusive(&lock);
    WakeConditionVariable(&wake);
}

/* ---- telling the interface ---- */

static void tell(void *arg)
{
    (void)arg;
    InterlockedExchange(&told, 0);
    events.changed(false);
}

static void counts(void)
{
    InterlockedExchange(&undo_n, history_undo_count());
    InterlockedExchange(&redo_n, history_redo_count());
}

static void took(void *p)
{
    project_set_current(p);
    events.changed(true);
}

void work_notify(bool structure)
{
    if (structure) jobs_to_ui(took, work ? project_ref(work) : NULL);
    else if (!InterlockedExchange(&told, 1)) jobs_to_ui(tell, NULL);
}

static void land(void *ticket)
{
    landed = (u32)(uintptr_t)ticket;
    if (awaited) { awaited = false; events.changed(true); }
}

static void say_refused(void *why) { events.refused(why); }
void work_refuse(const char *why) { jobs_to_ui(say_refused, (void *)why); }
void work_changed(void) { InterlockedIncrement(&changes); counts(); }

/* ---- the work ---- */

static void open_project(Project *p)
{
    history_clear();
    project_free(work);
    work = p;
    for (int i = 0; p && i < p->canvas.n; i++) nest_arrange(p->canvas.v[i]);           /* nobody else has it yet */
    InterlockedExchange(&changes, 0);
    counts();
    work_notify(true);
}

static void run_edit(const Edit *e)
{
    stroke_end();
    if (work) {
        bool undoable;
        const char *refused = NULL;
        const Project *base = history_base(e->gesture);
        Project *n = edit_apply(work, e, base, &undoable, &refused);
        if (refused) work_refuse(refused);
        if (n) {
            view_mark_changes(work, n);
            if (undoable && !base) history_push_project(work, n, e->gesture);
            else project_free(work);
            work = n;
            if (e->kind == EDIT_SELECT) counts();       /* it is not saved */
            else if (undoable) work_changed();
            work_notify(true);
        }
    }
}

static struct { Store *store; u32 canvas; int box[4]; } back;      /* what a step of pixels put back */

static void moved(u32 canvas, Store *s, int tx, int ty)
{
    const int box[4] = { tx * TILE, ty * TILE, (tx + 1) * TILE, (ty + 1) * TILE };
    for (int k = 0; k < 4; k++) back.box[k] = !back.store ? box[k] : k < 2 ? imin(back.box[k], box[k]) : imax(back.box[k], box[k]);
    back.store = s;
    back.canvas = canvas;
    int i = project_find(work, canvas);
    if (i >= 0) view_mark(work->canvas.v[i], s, tx, ty);
    if (i < 0 || i == work->active) return;
    Project *p = project_copy(work);            /* what changes is seen */
    p->active = i;
    project_free(work);
    work = p;
}

void work_lives(const Canvas *c, const Layer *l, const int box[4])
{
    for (int k = 0; k < c->layer.n; k++) {
        const Layer *o = &c->layer.v[k];
        int here[4], seen[4];
        if (o->live.of != l->id) continue;
        live_again(c, o, box, here);
        if (here[0] >= here[2] || here[1] >= here[3]) continue;
        InterlockedIncrement(&o->store->thumb.rev);
        if (o->shown) layer_dress_again(c, o, here, seen); else memcpy(seen, here, sizeof seen);
        view_area(c, k, seen);
    }
}

static void dress_back(void)
{
    int i = back.store ? project_find(work, back.canvas) : -1, seen[4];
    const Canvas *c = i < 0 ? NULL : work->canvas.v[i];
    for (int k = 0; c && k < c->layer.n; k++) {
        if (c->layer.v[k].store != back.store) continue;
        work_lives(c, &c->layer.v[k], back.box);
        if (!c->layer.v[k].shown) continue;
        layer_dress_again(c, &c->layer.v[k], back.box, seen);
        view_area(c, k, seen);
    }
    back.store = NULL;
}

static void step(bool forward)
{
    stroke_end();
    if (!work) return;
    Project *before = project_ref(work);
    if (history_move(&work, forward, moved)) {
        dress_back();
        if (work != before) view_mark_changes(before, work);
        work_changed();
        work_notify(true);
    }
    project_free(before);
}

typedef struct { void (*fn)(u32, const int *); u32 layer; int box[4]; } Bounds;
static void say_bounds(void *arg) { Bounds *b = arg; b->fn(b->layer, b->box); mem_free(b); }

static void find_bounds(void (*fn)(u32, const int *))
{
    if (!work) return;
    Bounds *b = mem_alloc(sizeof *b);
    const Canvas *c = work->canvas.v[work->active];
    const Layer *l = canvas_layer(c);
    Store *part = c->selected && !l->origin ? part_take(l->store, c->selected, false) : NULL;
    b->fn = fn;
    b->layer = l->id;
    if (!store_bounds(part ? part : l->store, b->box)) memset(b->box, 0, sizeof b->box);
    store_free(part);
    jobs_to_ui(say_bounds, b);
}

typedef struct { void (*fn)(Project *, void *); Project *p; void *user; } Frozen;
static void run_frozen(void *arg) { Frozen f = *(Frozen *)arg; mem_free(arg); f.fn(f.p, f.user); }

static void freeze(const Op *op)
{
    stroke_flush();
    Frozen *f = mem_alloc(sizeof *f);
    *f = (Frozen){ op->freeze, work ? project_freeze(work) : NULL, op->user };
    if (f->p) f->p->changes = (u32)changes;
    jobs_run_blocking(run_frozen, f);
}

static void run(const Op *op)
{
    switch (op->kind) {
    case OP_OPEN: stroke_end(); open_project(op->project); break;
    case OP_BEGIN: stroke_begin(&op->brush); break;
    case OP_TO: stroke_to(op->x, op->y, op->alpha); break;
    case OP_DAB: stroke_dab(op->x, op->y, op->size / 2, op->alpha); break;
    case OP_END: stroke_end(); break;
    case OP_UNDO: case OP_REDO: step(op->kind == OP_REDO); break;
    case OP_FILTER: filter_run(op->filter, op->user); break;
    case OP_EDIT: run_edit(op->edit); edit_free(op->edit); break;
    case OP_SHOW: InterlockedExchange(&showing, 0); break;      /* done below, once for all */
    case OP_BOUNDS: find_bounds(op->bounds); break;
    case OP_FREEZE: freeze(op); break;
    }
}

#define SETTLE 200              /* ms without anything to do after which a drag is over, or resting */
bool work_waiting(void) { return *(volatile int *)&queue.n != 0; }

/* Of several positions in one drag, only the last matters. */
static bool overtaken(const Op *a, const Op *b)
{
    return a->kind == OP_EDIT && b->kind == OP_EDIT && a->edit->gesture && a->edit->gesture == b->edit->gesture
        && a->edit->kind == b->edit->kind && a->edit->kind != EDIT_GUIDE_ADD && a->edit->kind != EDIT_RELATION_ADD
        && a->edit->layer == b->edit->layer && a->edit->canvas == b->edit->canvas;
}

static void loop(void *arg)
{
    (void)arg;
    VEC(Op) mine = { 0 };
    for (;;) {
        AcquireSRWLockExclusive(&lock);
        busy = false;
        if (!queue.n) WakeAllConditionVariable(&idle);
        while (!queue.n && !stopping) {
            if (!view_is_rough()) { SleepConditionVariableSRW(&wake, &lock, INFINITE, 0); continue; }
            if (SleepConditionVariableSRW(&wake, &lock, SETTLE, 0) || queue.n || stopping) continue;
            /* what was dragged is still: with all the care now */
            ReleaseSRWLockExclusive(&lock);
            view_settle();
            AcquireSRWLockExclusive(&lock);
        }
        if (stopping && !queue.n) { ReleaseSRWLockExclusive(&lock); break; }
        busy = true;
        mine.n = 0;
        for (int i = 0; i < queue.n; i++) vec_push(&mine, queue.v[i]);
        queue.n = 0;
        ReleaseSRWLockExclusive(&lock);
        u32 edited = 0;
        view_hurry(false);
        for (int i = 0; i < mine.n; i++) {
            if (mine.v[i].kind == OP_EDIT) { edited = mine.v[i].ticket; if (mine.v[i].edit->gesture) view_hurry(true); }
            if (i + 1 < mine.n && overtaken(&mine.v[i], &mine.v[i + 1])) { edit_free(mine.v[i].edit); continue; }
            run(&mine.v[i]);
        }
        stroke_flush();
        view_refresh(true);
        if (edited) jobs_to_ui(land, (void *)(uintptr_t)edited);
    }
    vec_free(&mine);
    stroke_end();
    history_clear();
    project_free(work);
    work = NULL;
}

/* ---- from the interface ---- */

void paint_start(const PaintEvents *ev)
{
    events = *ev;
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

void paint_wait(void)
{
    AcquireSRWLockExclusive(&lock);
    while (queue.n || busy) SleepConditionVariableSRW(&idle, &lock, INFINITE, 0);
    ReleaseSRWLockExclusive(&lock);
}

u32 paint_ticket(void)
{
    AcquireSRWLockShared(&lock);
    u32 t = asked;
    ReleaseSRWLockShared(&lock);
    return t;
}

bool paint_landed(u32 ticket)
{
    if ((i32)(landed - ticket) >= 0) return true;
    awaited = true;
    return false;
}

void paint_open(Project *p) { push((Op){ .kind = OP_OPEN, .project = p }); }
void paint_undo(void) { push((Op){ .kind = OP_UNDO }); }
void paint_redo(void) { push((Op){ .kind = OP_REDO }); }
bool paint_can_undo(void) { return undo_n > 0; }
bool paint_can_redo(void) { return redo_n > 0; }
u32 paint_changes(void) { return (u32)changes; }
u64 paint_history_bytes(void) { return history_bytes(); }

void paint_begin(const Brush *b) { push((Op){ .kind = OP_BEGIN, .brush = *b }); }
void paint_to(float x, float y) { paint_pressed(x, y, 1); }
void paint_pressed(float x, float y, float pressure) { push((Op){ .kind = OP_TO, .x = x, .y = y, .alpha = pressure }); }
void paint_dab(float x, float y, float size, float a) { push((Op){ .kind = OP_DAB, .x = x, .y = y, .size = size, .alpha = a }); }
void paint_end(void) { push((Op){ .kind = OP_END }); }
void paint_filter(PaintFilter fn, void *user) { push((Op){ .kind = OP_FILTER, .filter = fn, .user = user }); }
void paint_show(void) { if (!InterlockedExchange(&showing, 1)) push((Op){ .kind = OP_SHOW }); }
void paint_bounds(void (*fn)(u32, const int *)) { push((Op){ .kind = OP_BOUNDS, .bounds = fn }); }
void paint_freeze(void (*job)(Project *, void *), void *user) { push((Op){ .kind = OP_FREEZE, .freeze = job, .user = user }); }

void edit_do(Edit e)
{
    Edit *copy = mem_alloc(sizeof *copy);
    *copy = e;
    push((Op){ .kind = OP_EDIT, .edit = copy });
}
