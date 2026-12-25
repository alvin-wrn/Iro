#include "panels/folds.h"
#include "canvas/ties.h"
#include "panels/fx_props.h"
#include "panels/tie_props.h"

static VEC(u32) other;                  /* those that are not as they come */

static int find(u32 key)
{
    for (int i = 0; i < other.n; i++) if (other.v[i] == key) return i;
    return -1;
}

static u32 key_of(u32 layer, Fold f) { return layer * FOLDS + (u32)f; }

bool fold_is_open(u32 layer, Fold f) { return find(key_of(layer, f)) >= 0; }

void fold_set(u32 layer, Fold f, bool open)
{
    if (fold_is_open(layer, f) == open) return;
    u32 key = key_of(layer, f);
    int k = find(key);
    if (k >= 0) vec_remove(&other, k); else vec_push(&other, key);
    ui_dirty_all();
}

static void show(u32 layer, Fold f) { fold_set(layer, FOLD_LAYER, true); fold_set(layer, f, true); }

void folds_follow(const Canvas *c)
{
    static struct { u32 guide, in, layer; int fx; } seen = { .fx = -1 };
    u32 guide = 0, in_ = 0, layer = 0;
    for (int i = 0; i < ties.n; i++) if (ties.pick[i].kind == END_GUIDE) guide = ties.pick[i].id;
    int g = guide ? canvas_find_guide(c, guide) : -1, fx = fx_picked(c);
    if (g >= 0) in_ = c->guide.v[g].layer;
    if (fx >= 0) layer = canvas_layer(c)->id;
    if (in_ && (guide != seen.guide || in_ != seen.in)) show(in_, FOLD_GUIDES);
    if (layer && (layer != seen.layer || fx != seen.fx)) show(layer, FOLD_EFFECTS);
    static u32 tied;
    const Relation *t = tie_chosen(c);
    if (t && t->id != tied) {
        bool open = tie_touches(c, t, 0) && fold_is_open(0, FOLD_TIES), root = tie_touches(c, t, 0);
        for (int i = 0; i < c->layer.n && !open && !root; i++) { u32 l = c->layer.v[i].id; open = tie_touches(c, t, l) && fold_is_open(l, FOLD_LAYER) && fold_is_open(l, FOLD_TIES); }
        if (root) fold_set(0, FOLD_TIES, true);
        for (int i = c->layer.n - 1; i >= 0 && !open && !root; i--) if (tie_touches(c, t, c->layer.v[i].id)) { show(c->layer.v[i].id, FOLD_TIES); open = true; }
    }
    tied = t ? t->id : 0;
    seen.guide = guide;
    seen.in = in_;
    seen.layer = layer;
    seen.fx = fx;
}
