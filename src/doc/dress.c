#include "doc/dress.h"
#include "doc/live.h"
#include "fx/fx.h"

void layer_dress(const Canvas *c, Layer *l)
{
    if (!l->shown && effects_work(l->fx)) l->shown = fx_render(l->store, l->fx, c->tw, c->th, (const double[4]){ 0, 0, c->w, c->h });
}

void canvas_dress(Canvas *c)
{
    live_make(c);
    for (int i = 0; i < c->layer.n; i++) if (!layer_unseen(&c->layer.v[i]) && c->layer.v[i].opacity) layer_dress(c, &c->layer.v[i]);
}

void layer_dress_again(const Canvas *c, const Layer *l, const int box[4], int seen[4])
{
    const int all[4] = { 0, 0, c->w, c->h };
    const double page[4] = { 0, 0, c->w, c->h };
    int reach = fx_reach(l->fx), shape[4], old[4];
    if (box && !(l->shown && fx_by_shape(l->fx))) {
        for (int i = 0; i < 4; i++) seen[i] = box[i] + (i < 2 ? -reach : reach);
        if (l->shown && store_bounds(l->store, shape)) fx_update(l->store, l->fx, shape, l->shown, seen, page);
        else if (l->shown) fx_update(l->store, l->fx, seen, l->shown, seen, page);
        return;
    }
    memcpy(seen, all, sizeof all);
    if (!l->shown) return;
    /* where it was and where it is now */
    bool was = store_bounds(l->shown, old), is = store_bounds(l->store, shape);
    if (!was && !is) return;
    for (int i = 0; i < 4; i++) {
        int now = is ? shape[i] + (i < 2 ? -reach : reach) : old[i];
        seen[i] = !was ? now : i < 2 ? imin(old[i], now) : imax(old[i], now);
    }
    fx_update(l->store, l->fx, is ? shape : seen, l->shown, seen, page);
}
