#include "tools/links.h"
#include "doc/edit.h"
#include "i18n/lang.h"
#include "ui/widgets.h"

typedef VEC(const char *) Names;
typedef VEC(u32) Ids;

/* One among several layers, or none. */
static void choose(Rect *c, const char *key, const Names *names, const Ids *ids, u32 now, u32 layer, EditKind kind)
{
    int at = 0;
    for (int i = 0; i < ids->n; i++) if (ids->v[i] == now) at = i;
    draw_text(cut_top(c, dp(18)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(key));
    if (dropdown(ui_id(key, 0), cut_top(c, dp(ROW_H)), names->v, names->n, NULL, &at)) edit_do((Edit){ .kind = kind, .layer = layer, .a = (int)ids->v[at] });
    cut_top(c, dp(ROW_GAP));
}

void link_follow(Rect *c)
{
    const Canvas *cv = project_canvas();
    if (!cv || cv->layer.n < 2) return;
    const Layer *l = canvas_layer(cv);
    Names names = { 0 };
    Ids ids = { 0 };
    vec_push(&names, tr("links.none"));
    vec_push(&ids, 0);
    for (int i = cv->layer.n - 1; i >= 0; i--) {
        const Layer *o = &cv->layer.v[i];
        if (o == l || canvas_follows(cv, o->id, l->id)) continue;
        vec_push(&names, o->name);
        vec_push(&ids, o->id);
    }
    cut_top(c, dp(6));
    choose(c, "links.follow", &names, &ids, l->follow, l->id, EDIT_LAYER_FOLLOW);
    cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr("links.follow.hint"), true));
    vec_free(&names);
    vec_free(&ids);
}

void link_text(Rect *c)
{
    const Project *p = project_current();
    const Layer *l = project_canvas() ? canvas_layer(project_canvas()) : NULL;
    if (!l || !l->origin || l->origin->kind != ORIGIN_TEXT) return;
    Names names = { 0 };
    Ids ids = { 0 };
    u32 now = 0;
    vec_push(&names, tr("links.none"));
    vec_push(&ids, 0);
    for (int k = 0; k < p->canvas.n; k++) for (int i = p->canvas.v[k]->layer.n - 1; i >= 0; i--) {
        const Layer *o = &p->canvas.v[k]->layer.v[i];
        if (o == l || !o->origin || o->origin->kind != ORIGIN_TEXT) continue;
        vec_push(&names, o->name);
        vec_push(&ids, o->id);
        if (l->twins && o->twins == l->twins && !now) now = o->id;
    }
    if (names.n > 1) {
        cut_top(c, dp(6));
        choose(c, "links.text", &names, &ids, now, l->id, EDIT_LAYER_TWIN);
        cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.muted, tr("links.text.hint"), true));
    }
    vec_free(&names);
    vec_free(&ids);
}
