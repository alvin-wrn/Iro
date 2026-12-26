#include "panels/picks.h"
#include "canvas/ties.h"
#include "core/idmap.h"
#include "core/str.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "panels/folds.h"

static VEC(u32) picks;
static bool grouping;                   /* the new group is to be chosen when it is there */
static u32 last, seen_guide;            /* where a range begins; the guide that was chosen on the canvas */

static int find(u32 id)
{
    for (int i = 0; i < picks.n; i++) if (picks.v[i] == id) return i;
    return -1;
}

int picks_count(void) { return picks.n; }
bool picks_has(u32 id) { return find(id) >= 0; }

int picks_drawn(const Canvas *c, u32 **id)
{
    int n = 0, inside = -1;             /* up to where what comes is in one that was taken */
    *id = mem_alloc((size_t)(picks.n + 1) * sizeof **id);
    for (int i = 0; i < c->tree.n && n < picks.n; i++) {
        if (i < inside || c->tree.v[i].kind == NEST_GUIDE || !picks_has(c->tree.v[i].id)) continue;
        (*id)[n++] = c->tree.v[i].id;
        inside = nest_end(c, i);
    }
    return n;
}

static void only(u32 id) { picks.n = 0; vec_push(&picks, id); last = id; }

void picks_tidy(const Canvas *c)
{
    IdMap at;
    int n = 0;
    bool layers = false, active = false;
    static int groups;
    u32 now = canvas_layer(c)->id, guide = 0;
    if (grouping && c->group.n > groups && picks.n) {
        int k = nest_find(c, picks.v[0]);
        if (k >= 0 && canvas_find_group(c, c->tree.v[k].up) >= 0) only(c->tree.v[k].up);
        grouping = false;
    }
    groups = c->group.n;
    idmap_make(&at, c->tree.n);
    for (int i = 0; i < c->tree.n; i++) idmap_put(&at, c->tree.v[i].id, i);
    for (int i = 0; i < picks.n; i++) {
        int k = idmap_get(&at, picks.v[i]);
        if (k < 0) continue;
        layers |= c->tree.v[k].kind == NEST_LAYER;
        active |= picks.v[i] == now;
        picks.v[n++] = picks.v[i];
    }
    picks.n = n;
    for (int i = 0; i < ties.n; i++) if (ties.pick[i].kind == END_GUIDE) guide = ties.pick[i].id;
    if (guide != seen_guide) {
        if (guide && !picks_has(guide)) only(guide);
        for (int i = picks.n - 1; !guide && i >= 0; i--) { int k = idmap_get(&at, picks.v[i]); if (c->tree.v[k].kind == NEST_GUIDE) vec_remove(&picks, i); }
        seen_guide = guide;
    }
    idmap_free(&at);
    if (!picks.n || (layers && !active)) only(now);
}

void picks_choose(const Canvas *c, u32 id, PickHow how)
{
    int k = nest_find(c, id), from = nest_find(c, last);
    if (k < 0) return;
    NestKind kind = c->tree.v[k].kind;
    if (how == PICK_RANGE && from >= 0) {
        picks.n = 0;
        for (int i = imin(k, from); i <= imax(k, from); i++) {
            const Nested *t = &c->tree.v[i];
            int g = t->kind == NEST_GROUP ? canvas_find_group(c, t->id) : -1;
            vec_push(&picks, t->id);
            if (g >= 0 && c->group.v[g].folded) i = nest_end(c, i) - 1;        /* what is in it is not seen, and goes with it */
            if (t->kind == NEST_LAYER && !(fold_is_open(t->id, FOLD_LAYER) && fold_is_open(t->id, FOLD_GUIDES))) i = nest_end(c, i) - 1;
        }
    } else if (how == PICK_MORE) {
        int i = find(id);
        if (i >= 0 && picks.n > 1) {
            vec_remove(&picks, i);
            if (kind == NEST_GUIDE && ties_picked(END_GUIDE, id)) ties_pick((End){ .kind = END_GUIDE, .id = id }, true);
            /* one of those that stay is painted on */
            for (int q = 0; q < picks.n && kind == NEST_LAYER && canvas_layer(c)->id == id; q++) if (canvas_find_layer(c, picks.v[q]) >= 0) { edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = picks.v[q] }); break; }
            return;
        }
        if (i < 0) vec_push(&picks, id);
        last = id;
    } else only(id);
    if (kind == NEST_GUIDE) { if (!ties_picked(END_GUIDE, id)) ties_pick((End){ .kind = END_GUIDE, .id = id }, how != PICK_ONE); seen_guide = id; }
    else if (how == PICK_ONE) { ties.n = 0; seen_guide = 0; }
    if (kind == NEST_LAYER && canvas_layer(c)->id != id) edit_do((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = id });
    ui_dirty_all();
}

static Edit with(EditKind kind)
{
    Edit e = { .kind = kind, .nids = picks.n, .ids = mem_alloc((size_t)(picks.n + 1) * sizeof *e.ids) };
    memcpy(e.ids, picks.v, (size_t)picks.n * sizeof *e.ids);
    return e;
}

void picks_group(void)
{
    Edit e = with(EDIT_GROUP_ADD);
    snprintf(e.text, sizeof e.text, "%s %d", tr("group"), project_canvas()->group.n + 1);
    edit_do(e);
    grouping = true;
}

u32 picks_group_id(const Canvas *c) { return c && picks.n == 1 && canvas_find_group(c, picks.v[0]) >= 0 ? picks.v[0] : 0; }
void picks_ungroup(void) { if (picks_group_id(project_canvas())) edit_do((Edit){ .kind = EDIT_GROUP_BREAK, .node = picks.v[0] }); }
void picks_delete(void) { edit_do(with(EDIT_NODE_DELETE)); }
void picks_move(u32 up, u32 before) { Edit e = with(EDIT_NODE_MOVE); e.up = up; e.before = before; edit_do(e); }
void picks_turn(bool lock, bool on) { Edit e = with(lock ? EDIT_NODE_LOCKED : EDIT_NODE_HIDDEN); e.a = on; edit_do(e); }
