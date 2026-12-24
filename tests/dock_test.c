#include "dock/tree.h"
#include "test.h"

static Rect where(const Tree *t, const char *p) { int i; Node *n = tree_find(t, p, &i); return n ? n->r : (Rect){ -1, -1, -1, -1 }; }

int main(void)
{
    const Rect area = { 0, 0, 1200, 800 };
    int i;
    Tree t = { 0 };
    tree_insert(&t, NULL, SIDE_CENTER, tree_leaf("canvas", 800));
    tree_insert(&t, NULL, SIDE_RIGHT, tree_leaf("color", 300));
    tree_insert(&t, tree_find(&t, "color", &i), SIDE_BOTTOM, tree_leaf("options", 300));
    tree_insert(&t, NULL, SIDE_LEFT, tree_leaf("tools", 96));
    tree_layout(&t, area, 5, 1);
    CHECK(where(&t, "tools").x0 == 0 && where(&t, "tools").x1 == 96);
    CHECK(where(&t, "color").x1 == 1200 && where(&t, "color").x0 == 900);
    CHECK(where(&t, "options").x0 == 900 && where(&t, "options").y1 == 800);
    CHECK(where(&t, "canvas").x0 == 101 && where(&t, "canvas").x1 == 895);  /* it takes what is left */
    CHECK(where(&t, "color").y1 + 5 == where(&t, "options").y0);

    /* tabs in a group, and the order of them */
    tree_add_tab(tree_find(&t, "color", &i), "palette", 0);
    CHECK(tree_find(&t, "palette", &i) == tree_find(&t, "color", &i) && i == 1);

    /* saved and read, it is the same */
    JsonOut w = { 0 };
    JsonDoc d;
    Tree u = { 0 };
    jw_begin(&w, NULL, 0x7B);
    tree_save(&t, &w, "layout");
    jw_end(&w, 0x7D);
    CHECK(json_parse(&d, w.sb.s, w.sb.n) && tree_load(&u, json_get(d.root, "layout")));
    tree_layout(&u, area, 5, 1);
    static const char *const all[] = { "canvas", "color", "options", "tools", "palette" };
    for (int k = 0; k < 5; k++) { Rect a = where(&t, all[k]), b = where(&u, all[k]); CHECK(!memcmp(&a, &b, sizeof a)); }
    json_free(&d);
    tree_free(&u);

    /* what is left empty goes, and with the last one, everything */
    tree_remove(&t, "color");
    tree_remove(&t, "palette");
    tree_layout(&t, area, 5, 1);
    CHECK(where(&t, "options").y0 == 0 && where(&t, "options").y1 == 800);
    tree_remove(&t, "tools");
    tree_remove(&t, "options");
    tree_layout(&t, area, 5, 1);
    CHECK(where(&t, "canvas").x0 == 0 && where(&t, "canvas").x1 == 1200);
    tree_remove(&t, "canvas");
    CHECK(!t.root);

    /* any order of putting and taking keeps every panel once and inside the area */
    char names[12][8];
    bool in_[12] = { 0 };
    u32 r = 12345;
    for (int k = 0; k < 12; k++) snprintf(names[k], 8, "p%d", k);
    for (int step = 0; step < 4000; step++) {
        r = r * 1664525 + 1013904223;
        int p = (int)(r >> 8) % 12, q = (int)(r >> 16) % 12, side = (int)(r >> 24) % 5;
        if (in_[p]) { tree_remove(&t, names[p]); in_[p] = false; }
        else {
            Node *at = in_[q] ? tree_find(&t, names[q], &i) : NULL;
            if (at && side == SIDE_CENTER) tree_add_tab(at, names[p], (int)(r >> 28) % (at->tab.n + 1));
            else tree_insert(&t, at, (Side)(side ? side : 1), tree_leaf(names[p], 100 + (float)(r % 300)));
            in_[p] = true;
        }
        tree_layout(&t, area, 5, 1);
        bool ok = true;
        for (int k = 0; k < 12; k++) {
            ok &= (tree_find(&t, names[k], &i) != NULL) == in_[k];
            Rect b = where(&t, names[k]);
            if (in_[k]) ok &= b.x0 >= -1 && b.y0 >= -1 && b.x1 <= 1201 && b.y1 <= 801;
        }
        if (!ok) { CHECK(ok); break; }
    }
    CHECK(true);
    tree_free(&t);
    return REPORT("dock");
}
