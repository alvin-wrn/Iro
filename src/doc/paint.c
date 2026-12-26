/* The paint thread and its queue. */
#include "doc/dress.h"
#include "doc/edit.h"
#include "doc/ink.h"
#include "doc/live.h"
#include "doc/paint_internal.h"
#include "doc/part.h"
#include "doc/refs.h"
#include "jobs/jobs.h"

typedef enum { OP_OPEN, OP_BEGIN, OP_TO, OP_DAB, OP_END, OP_UNDO, OP_REDO, OP_FILTER, OP_EDIT, OP_SHOW, OP_BOUNDS, OP_FREEZE, OP_RUN, OP_REFS } Kind;
typedef struct {
    Kind kind;
    float x, y, size, alpha;
    Brush brush;
    Project *project;
    PaintFilter filter;
    void (*bounds)(u32, const int *);
    void (*freeze)(Project *, void *);
    PaintJob job;
    void (*then)(void *);
    void *user;
    Edit *edit;
    u32 ticket, layer;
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
static bool quiet;              /* only of the paint thread, as the next one */
static const char *why_not;
bool (*paint_after)(void);

bool work_quiet(void) { return quiet; }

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
    if (quiet) return;
    if (structure) jobs_to_ui(took, work ? project_ref(work) : NULL);
    else if (!InterlockedExchange(&told, 1)) jobs_to_ui(tell, NULL);
}

static void land(void *ticket)
{
    landed = (u32)(uintptr_t)ticket;
    if (awaited) { awaited = false; events.changed(true); }
}

static void say_refused(void *why) { events.refused(why); }
void work_refuse(const char *why) { if (quiet) why_not = why; else jobs_to_ui(say_refused, (void *)why); }
void work_changed(void) { if (quiet) return; InterlockedIncrement(&changes); counts(); }

void work_step(Project *before) { if (quiet) project_free(before); else history_push_project(before, work, 0); }
void work_step_blocks(u32 canvas, Store *s, SavedVec *v, InkLog *ink)
{
    if (!quiet) { history_push_blocks(canvas, s, v, ink); return; }
    ink_free(ink);
    for (int i = 0; i < v->n; i++) block_free(v->v[i].block);
    vec_free(v);
}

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

static void begin_quiet(void) { quiet = true; why_not = NULL; edit_undressed(true); }
static void end_quiet(void) { run_dress(); edit_undressed(false); quiet = false; }

static void do_edit(const Edit *e)
{
    stroke_end();
    if (!work) return;
    bool undoable;
    const char *refused = NULL;
    const Project *base = history_base(e->gesture);
    Project *n = edit_apply(work, e, base, &undoable, &refused), *before = work;
    if (refused) work_refuse(refused);
    if (!n) return;
    work = n;
    if (n->rules && undoable && paint_after) { begin_quiet(); paint_after(); end_quiet(); }
    view_mark_changes(before, work);
    if (undoable && !base) history_push_project(before, work, e->gesture);
    else project_free(before);
    if (e->kind == EDIT_SELECT) counts();       /* it is not saved */
    else if (undoable) work_changed();
    work_notify(true);
}

/* ---- many as one ---- */

const Project *run_project(void) { return work; }

static void take(Project *n) { project_free(work); work = n; }

void run_dress(void)
{
    for (int i = 0; work && i < work->canvas.n; i++) canvas_dress(work->canvas.v[i]);
}

/* What is selected of the canvas is put away, or put back. */
static Cover *swap_selected(int i, Cover *with)
{
    Project *n = project_copy(work);
    Canvas *c = project_edit(n, i);
    Cover *was = c->selected;
    c->selected = with;
    take(n);
    return was;
}

bool run_edit(const Edit *e, bool whole, const char **refused)
{
    bool undoable;
    *refused = NULL;
    int i = e->canvas ? project_find(work, e->canvas) : work->active;
    u32 canvas = i < 0 ? 0 : work->canvas.v[i]->id;
    whole = whole && i >= 0 && work->canvas.v[i]->selected;
    Cover *selected = whole ? swap_selected(i, NULL) : NULL;
    Project *n = edit_apply(work, e, NULL, &undoable, refused);
    if (n) take(n);
    if (whole && (i = project_find(work, canvas)) >= 0) selected = swap_selected(i, selected);
    cover_free(selected);
    return !*refused;
}

/* That layer is the one that is painted on; and then the one it was. */
static bool choose(u32 canvas, u32 layer)
{
    const char *no;
    return run_edit(&(Edit){ .kind = EDIT_CANVAS_CHOOSE, .canvas = canvas }, false, &no) && run_edit(&(Edit){ .kind = EDIT_LAYER_CHOOSE, .canvas = canvas, .layer = layer }, false, &no);
}

typedef struct { u32 canvas, layer, on; } Chosen;

static bool choose_painted(u32 layer, Chosen *was)
{
    const Canvas *c = work->canvas.v[work->active];
    was->canvas = c->id;
    for (int i = 0; i < work->canvas.n; i++) {
        c = work->canvas.v[i];
        if (canvas_find_layer(c, layer) < 0) continue;
        was->on = c->id;
        was->layer = canvas_layer(c)->id;
        return choose(c->id, layer);
    }
    return false;
}

static void choose_back(const Chosen *was) { choose(was->on, was->layer); choose(was->canvas, 0); }

bool run_stroke(u32 layer, const Brush *b, const float (*pt)[3], int n, const char **refused)
{
    Chosen was;
    why_not = NULL;
    if (choose_painted(layer, &was)) {
        stroke_begin(b);
        for (int i = 0; i < n; i++) stroke_to(pt[i][0], pt[i][1], pt[i][2]);
        stroke_end();
        choose_back(&was);
    }
    *refused = why_not;
    return !why_not;
}

bool run_filter(u32 layer, PaintFilter fn, void *user, const char **refused)
{
    Chosen was;
    why_not = NULL;
    if (choose_painted(layer, &was)) { filter_run(fn, user); choose_back(&was); }
    *refused = why_not;
    return !why_not;
}

void run_rules(Rules *r)
{
    Project *n = project_copy(work);
    rules_free(n->rules);
    n->rules = r;
    take(n);
}

static void run_job(PaintJob fn, void *user)
{
    stroke_end();
    Project *before = work ? project_ref(work) : NULL;
    begin_quiet();
    bool good = fn(user) && work;
    if (good) end_quiet();
    else { edit_undressed(false); quiet = false; if (before) take(project_ref(before)); }
    if (good && work != before) {
        view_mark_changes(before, work);
        history_push_project(before, work, 0);
        work_changed();
        work_notify(true);
    } else project_free(before);
}

Project *paint_run_alone(Project *p, PaintJob fn, void *user)
{
    work = p;
    begin_quiet();
    bool good = fn(user);
    end_quiet();
    p = work;
    work = NULL;
    if (!good) project_free(p);
    return good ? p : NULL;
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

void work_refit(u32 canvas)
{
    int i = work ? project_find(work, canvas) : -1;
    bool any = false, moved_ = false;
    for (int k = 0; i >= 0 && k < work->canvas.v[i]->relation.n; k++) for (int q = 0; q < 2; q++) { const End *e = q ? &work->canvas.v[i]->relation.v[k].b : &work->canvas.v[i]->relation.v[k].a; any |= e->kind == END_LAYER && e->part; }
    if (!any) return;
    Project *n = project_copy(work), *before = work;
    if (!edit_refit(n, i, &moved_)) { project_free(n); return; }
    work = n;
    if (!quiet) view_mark_changes(before, work);
    /* guides go back by themselves when the pixels do; layers do not */
    if (moved_) work_step(before); else project_free(before);
    work_notify(true);
}

static void step(bool forward)
{
    stroke_end();
    if (!work) return;
    Project *before = project_ref(work);
    if (history_move(&work, forward, moved)) {
        u32 canvas = back.store ? back.canvas : 0;
        dress_back();
        if (canvas) work_refit(canvas);
        if (work != before) view_mark_changes(before, work);
        work_changed();
        work_notify(true);
    }
    project_free(before);
}

typedef struct { void (*fn)(u32, const int *); u32 layer; int box[4]; } Bounds;
static void say_bounds(void *arg) { Bounds *b = arg; b->fn(b->layer, b->box); mem_free(b); }

static void find_refs(u32 layer)
{
    RefFrame f;
    for (int i = 0; work && i < work->canvas.n; i++) {
        int k = canvas_find_layer(work->canvas.v[i], layer);
        if (k >= 0) refs_layer(work->canvas.v[i], &work->canvas.v[i]->layer.v[k], &f);
    }
    work_notify(false);
}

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
    InkLog *was = stroke_swap(NULL, false);
    *f = (Frozen){ op->freeze, work ? project_freeze(work) : NULL, op->user };
    stroke_swap(was, true);
    if (f->p) f->p->changes = (u32)changes;
    jobs_run_blocking(run_frozen, f);
}

static void run(const Op *op)
{
    switch (op->kind) {
    case OP_OPEN: stroke_end(); open_project(op->project); break;
    case OP_BEGIN: stroke_begin(&op->brush); nib_free(op->brush.nib); mem_free((void *)op->brush.sway); break;
    case OP_TO: stroke_to(op->x, op->y, op->alpha); break;
    case OP_DAB: stroke_dab(op->x, op->y, op->size / 2, op->alpha); break;
    case OP_END: stroke_end(); break;
    case OP_UNDO: case OP_REDO: step(op->kind == OP_REDO); break;
    case OP_FILTER: filter_run(op->filter, op->user); break;
    case OP_RUN: run_job(op->job, op->user); if (op->then) jobs_to_ui(op->then, op->user); break;
    case OP_EDIT: do_edit(op->edit); edit_free(op->edit); break;
    case OP_SHOW: InterlockedExchange(&showing, 0); break;      /* done below, once for all */
    case OP_REFS: find_refs(op->layer); break;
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
        && a->edit->kind == b->edit->kind && a->edit->kind != EDIT_GUIDE_ADD && !(a->edit->kind == EDIT_GUIDE_PUT && a->edit->a < 0) && a->edit->kind != EDIT_RELATION_ADD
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

void paint_begin(const Brush *b)
{
    Op op = { .kind = OP_BEGIN, .brush = *b };
    nib_ref(b->nib);
    if (b->sway) {
        Sway *own = mem_alloc(SWAYS * sizeof *own);
        memcpy(own, b->sway, SWAYS * sizeof *own);
        op.brush.sway = own;
    }
    push(op);
}
void paint_to(float x, float y) { paint_pressed(x, y, 1); }
void paint_pressed(float x, float y, float pressure) { push((Op){ .kind = OP_TO, .x = x, .y = y, .alpha = pressure }); }
void paint_dab(float x, float y, float size, float a) { push((Op){ .kind = OP_DAB, .x = x, .y = y, .size = size, .alpha = a }); }
void paint_end(void) { push((Op){ .kind = OP_END }); }
void paint_filter(PaintFilter fn, void *user) { push((Op){ .kind = OP_FILTER, .filter = fn, .user = user }); }
void paint_show(void) { if (!InterlockedExchange(&showing, 1)) push((Op){ .kind = OP_SHOW }); }
void paint_refs(u32 layer) { push((Op){ .kind = OP_REFS, .layer = layer }); }
void paint_bounds(void (*fn)(u32, const int *)) { push((Op){ .kind = OP_BOUNDS, .bounds = fn }); }
void paint_freeze(void (*job)(Project *, void *), void *user) { push((Op){ .kind = OP_FREEZE, .freeze = job, .user = user }); }

void paint_run(PaintJob fn, void (*then)(void *), void *user) { push((Op){ .kind = OP_RUN, .job = fn, .then = then, .user = user }); }

u32 (*edit_gesture)(void);

void edit_do(Edit e)
{
    if (!e.gesture && edit_gesture) e.gesture = edit_gesture();
    Edit *copy = mem_alloc(sizeof *copy);
    *copy = e;
    push((Op){ .kind = OP_EDIT, .edit = copy });
}
