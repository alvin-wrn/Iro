/* Layers, guides and groups in order: small cases, thousands of random changes, and hundreds of layers. */
#include "core/idmap.h"
#include "doc/edit.h"
#include "platform/clock.h"
#include "test.h"

static u32 rnd(u32 n) { static u32 s = 11; s = s * 1664525 + 1013904223; return (s >> 8) % n; }

static Canvas *make(int layers, int guides)
{
    Canvas *c = canvas_make("c", 512, 512, 0, "1");
    for (int i = 1; i < layers; i++) {
        Layer l = { .id = doc_new_id(), .store = store_new(0, 0, c->tw, c->th), .opacity = 100 };
        vec_push(&c->layer, l);
    }
    for (int i = 0; i < guides; i++) { Guide g = guide_line(i, i, 90); g.id = doc_new_id(); vec_push(&c->guide, g); }
    nest_arrange(c);
    return c;
}

/* What has to be true always. */
static bool right(const Canvas *c)
{
    int layer = c->layer.n, up[64] = { 0 };
    if (c->tree.n != c->layer.n + c->guide.n + c->group.n) return false;
    for (int i = 0; i < c->tree.n; i++) {
        const Nested *t = &c->tree.v[i];
        int above = nest_find(c, t->up);
        if (nest_find(c, t->id) != i || (t->up && above < 0) || t->depth > 60) return false;
        if (t->depth != (above < 0 ? 0 : c->tree.v[above].depth + 1) || (t->depth && up[t->depth - 1] != above)) return false;
        up[t->depth] = i;
        bool hidden = false;
        for (int k = above; k >= 0; k = nest_find(c, c->tree.v[k].up)) { int g = canvas_find_group(c, c->tree.v[k].id); hidden |= g >= 0 && c->group.v[g].hidden; }
        if (t->kind == NEST_LAYER) { if (c->layer.v[--layer].id != t->id || c->layer.v[layer].veiled != hidden) return false; }
        if (t->kind == NEST_GUIDE) { const Guide *g = &c->guide.v[canvas_find_guide(c, t->id)]; if (g->veiled != hidden || (g->layer && g->layer != t->up) || (above >= 0 && c->tree.v[above].kind == NEST_LAYER && g->layer != t->up)) return false; }
        if (above >= 0 && c->tree.v[above].kind == NEST_GUIDE) return false;
        if (above >= 0 && c->tree.v[above].kind == NEST_LAYER && t->kind != NEST_GUIDE) return false;
    }
    return true;
}

static void small(void)
{
    Canvas *c = make(4, 1);
    u32 l[4], g = c->guide.v[0].id, group = doc_new_id();
    for (int i = 0; i < 4; i++) l[i] = c->layer.v[i].id;
    CHECK(right(c) && c->tree.v[0].id == g && c->tree.v[1].id == l[3] && c->tree.v[4].id == l[0]);
    /* two that are not together go to where the first one was */
    CHECK(nest_group(c, group, "G", (const u32[]){ l[0], l[2] }, 2));
    nest_arrange(c);
    CHECK(right(c) && c->layer.v[0].id == l[1] && c->layer.v[1].id == l[0] && c->layer.v[2].id == l[2] && c->layer.v[3].id == l[3]);
    CHECK(nest_end(c, nest_find(c, group)) == nest_find(c, group) + 3);
    CHECK(!nest_move(c, &group, 1, group, 0) && !nest_move(c, &group, 1, l[1], 0));
    c->group.v[0].hidden = true;
    nest_arrange(c);
    CHECK(layer_unseen(&c->layer.v[1]) && layer_unseen(&c->layer.v[2]) && !layer_unseen(&c->layer.v[0]));
    /* a guide in a layer goes with it */
    CHECK(nest_move(c, &g, 1, l[2], 0));
    nest_arrange(c);
    CHECK(right(c) && c->guide.v[0].layer == l[2] && guide_unseen(&c->guide.v[0]));
    c->guide.v[0].layer = 0;
    nest_arrange(c);
    CHECK(right(c) && c->tree.v[nest_find(c, g)].up == group);
    /* a new layer goes over the one it was put over, and in its group */
    Layer n = { .id = doc_new_id(), .store = store_new(0, 0, c->tw, c->th), .opacity = 100 };
    vec_insert(&c->layer, 2, n);
    nest_arrange(c);
    CHECK(right(c) && c->tree.v[nest_find(c, n.id)].up == group && c->layer.v[2].id == n.id);
    nest_ungroup(c, group);
    nest_arrange(c);
    CHECK(right(c) && c->group.n == 0 && c->layer.v[1].id == l[0] && c->layer.v[2].id == n.id && c->layer.v[3].id == l[2]);
    canvas_free(c);
}

static void any(void)
{
    Canvas *c = make(12, 6);
    bool ok = true, order = true;
    for (int turn = 0; turn < 20000 && ok; turn++) {
        u32 id[4], up = rnd(3) ? c->tree.v[rnd((u32)c->tree.n)].id : 0, before = 0;
        int n = 1 + (int)rnd(4);
        for (int i = 0; i < n; i++) id[i] = c->tree.v[rnd((u32)c->tree.n)].id;
        for (int i = 0; i < c->tree.n; i++) if (c->tree.v[i].up == up && !rnd(3)) before = c->tree.v[i].id;
        u32 what = rnd(20);
        if (what < 14) nest_move(c, id, n, up, before);
        else if (what == 14 && c->group.n < 12) nest_group(c, doc_new_id(), "g", id, n);
        else if (what == 15 && c->group.n) nest_ungroup(c, c->group.v[rnd((u32)c->group.n)].id);
        else if (what == 16 && c->group.n) c->group.v[rnd((u32)c->group.n)].hidden ^= 1;
        else if (what == 17) c->guide.v[rnd((u32)c->guide.n)].layer = rnd(2) ? c->layer.v[rnd((u32)c->layer.n)].id : 0;
        else if (what == 18 && c->group.n) { int gone = (int)rnd((u32)c->group.n); vec_remove(&c->group, gone); }          /* without a word */
        nest_arrange(c);
        ok = right(c);
        /* once more changes nothing */
        VEC(Nested) was = { 0 };
        for (int i = 0; i < c->tree.n; i++) vec_push(&was, c->tree.v[i]);
        nest_arrange(c);
        for (int i = 0; i < c->tree.n; i++) order &= was.v[i].id == c->tree.v[i].id && was.v[i].up == c->tree.v[i].up;
        vec_free(&was);
    }
    CHECK(ok);
    CHECK(order);
    canvas_free(c);
}

static void many(void)
{
    double each[2];
    for (int k = 0; k < 2; k++) {
        Canvas *c = make(k ? 8000 : 1000, k ? 8000 : 1000);
        each[k] = 1e9;
        for (int i = 0; i < 20; i++) {
            double t = clock_now();
            u32 id = c->tree.v[rnd((u32)c->tree.n)].id;
            nest_move(c, &id, 1, 0, c->tree.v[0].id == id ? 0 : c->tree.v[0].id);
            nest_arrange(c);
            each[k] = fmin(each[k], (clock_now() - t) * 1000);         /* the best one: the machine may be busy */
        }
        CHECK(k || right(c));
        canvas_free(c);
    }
    printf("arrange 2000: %.3f ms, 16000: %.3f ms\n", each[0], each[1]);
    CHECK(each[1] < fmax(each[0], .05) * 40);          /* 8 times as many, and not 64 times as long */
}

static void lengths(void)
{
    double v = 0;
    CHECK(unit_read("50%", UNIT_MM, 300, 1920, false, &v) && v == 960);
    CHECK(unit_read(" 12,5 % ", UNIT_MM, 300, 800, false, &v) && v == 100);
    CHECK(unit_read("25", UNIT_MM, 300, 800, true, &v) && v == 200);
    CHECK(unit_read("2 IN", UNIT_PX, 300, 800, true, &v) && v == 600);
    CHECK(unit_read("-7", UNIT_PX, 300, 800, false, &v) && v == -7);
    CHECK(!unit_read("x", UNIT_PX, 300, 800, false, &v) && !unit_read("", UNIT_PX, 300, 800, false, &v));
}

int main(void)
{
    lengths();
    small();
    any();
    many();
    return REPORT("nest");
}
