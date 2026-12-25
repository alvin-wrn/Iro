#include "ui/taborder.h"

typedef struct { u32 view, run; VEC(u32) now, before; } Order;
static VEC(Order) all;
static u32 want, asked;                 /* and in which run of the views */
static Rect place;
static bool hidden;

static Order *here(void)
{
    u32 view = ui_view_now();
    int i = 0;
    while (i < all.n && all.v[i].view != view) i++;
    if (i == all.n) { Order o = { .view = view }; vec_push(&all, o); }
    Order *o = &all.v[i];
    if (o->run != ui_run()) {           /* what it had in the last one is whole */
        o->run = ui_run();
        o->before.n = 0;
        for (int k = 0; k < o->now.n; k++) vec_push(&o->before, o->now.v[k]);
        o->now.n = 0;
    }
    return o;
}

bool tab_turn(u32 id)
{
    Order *o = here();
    vec_push(&o->now, id);
    if (want != id) return false;
    want = 0;
    return ui_run() - asked < 256;      /* if it was not there then, it is no longer its turn */
}

static void go(u32 id)
{
    want = id;
    asked = ui_run();
    ui_dirty_all();
}

void tab_from(u32 id, bool backwards)
{
    const Order *o = here();
    int n = o->before.n;
    for (int i = 0; i < n; i++) if (o->before.v[i] == id) { go(o->before.v[(i + (backwards ? n - 1 : 1)) % n]); return; }
}

void tab_first(bool backwards)
{
    const Order *o = here();
    int n = imax(o->before.n, o->now.n);
    const u32 *v = o->now.n == n ? o->now.v : o->before.v;
    if (n) go(v[backwards ? n - 1 : 0]);
}

void tab_seen(Rect r) { place = r; hidden = true; }

bool tab_wanted(Rect *r)
{
    if (!hidden) return false;
    hidden = false;
    *r = place;
    return true;
}
