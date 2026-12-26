/* Text into pixels: the outline of each letter, already turned and scaled, over
   every tile it touches. */
#include "doc/transform.h"
#include "files/resources.h"
#include "gfx/raster.h"
#include "jobs/jobs.h"
#include "media/fonts.h"
#include "media/media.h"
#include "media/retouch.h"
#include "media/typeset.h"

static Typeface *face_of(const Project *p, const char *res, const char *family, const char *style, int face)
{
    char where[520];
    Typeface *t = NULL;
    for (int i = 0; i < p->res.n && !t; i++) {
        if (strcmp(p->res.v[i].name, res)) continue;
        resource_where(p, &p->res.v[i], where, sizeof where);
        t = typeface_get(where, face);
    }
    if (!t && family[0] && fonts_find(family, style, where, sizeof where, &face)) t = typeface_get(where, face);
    return t;
}

bool letters_faces(const Project *p, const Origin *o, Faces *f)
{
    memset(f, 0, sizeof *f);
    Typeface *first = face_of(p, o->res, o->family, o->style, o->face);
    if (!first) return false;
    f->n = 1 + o->spares;
    f->face = mem_alloc((size_t)f->n * sizeof *f->face);
    f->v = mem_alloc((size_t)f->n * sizeof *f->v);
    f->face[0] = first;
    for (int i = 0; i < o->spares; i++) f->face[i + 1] = face_of(p, o->spare[i].res, o->spare[i].family, o->spare[i].style, o->spare[i].face);
    for (int i = 0; i < f->n; i++) f->v[i] = f->face[i] ? typeface_font(f->face[i]) : NULL;
    return true;
}

void letters_leave(Faces *f)
{
    for (int i = 0; i < f->n; i++) typeface_free(f->face[i]);
    mem_free(f->face);
    mem_free((void *)f->v);
    memset(f, 0, sizeof *f);
}

typedef struct { Letter l; Path path; float box[4]; } Shape;           /* turned, but at 0, 0. In perspective each letter has its own */
typedef struct { const Font *const *font; Shape *shape; const Origin *o; } Cutting;

static void cut(int i, void *ctx)
{
    const Cutting *c = ctx;
    Shape *s = &c->shape[i];
    const Letter *l = &s->l;
    const Font *font = c->font[l->font];
    const double *m = c->o->m;
    double most = fmax(hypot(m[0], m[3]), hypot(m[1], m[4])), ox = 0, oy = 0, k = 1. / font_units(font);
    float box[4], tol;
    bool bends = affine_bends(m);
    if (bends) {
        most = 0;
        if (!affine_at(m, l->x, l->y, &ox, &oy)) return;
        for (int i_ = 0; i_ < 8; i_++) {
            Affine there = affine_near(m, l->x + (i_ & 1 ? l->k : 0) - (i_ & 4 ? l->k : 0), l->y - (i_ & 2 ? l->k : 0));
            most = fmax(most, fmax(hypot(there.m[0], there.m[3]), hypot(there.m[1], there.m[4])));
        }
    }
    tol = (float)(.05 / fmax(l->k * most, 1e-9));
    if (l->form) {                      /* it is in sizes, and its y already goes down */
        path_reset(&s->path, tol);
        form_outline(l->form, &s->path);
        k = 1;
    } else {
        path_reset(&s->path, tol * (float)font_units(font));
        if (!font_outline(font, l->glyph, &s->path, box)) return;
    }
    s->box[0] = s->box[1] = 1e9f;
    s->box[2] = s->box[3] = -1e9f;
    for (int q = 0; q < s->path.pt.n; q++) {
        Pt *t = &s->path.pt.v[q];
        double x, y;
        const Letter here = { .k = l->k, .c = l->c, .s = l->s };
        letter_place(&here, t->x * k, l->form ? t->y : -t->y * k, &x, &y);
        double u = m[0] * x + m[1] * y, v = m[3] * x + m[4] * y;
        if (bends) {
            if (!affine_at(m, l->x + x, l->y + y, &u, &v)) { path_reset(&s->path, tol); return; }        /* it goes behind */
            u = fmax(-1e7, fmin(1e7, u - ox));
            v = fmax(-1e7, fmin(1e7, v - oy));
        }
        *t = (Pt){ (float)u, (float)v };
        s->box[0] = fmin2(s->box[0], t->x); s->box[1] = fmin2(s->box[1], t->y);
        s->box[2] = fmax2(s->box[2], t->x); s->box[3] = fmax2(s->box[3], t->y);
    }
}

typedef struct { const Shape *s; double x, y; int x0, y0, x1, y1; } Put;
typedef struct { Store *to; const Put *put; int n; u32 color; const Placed *over; int overs; } Fill;

static void fill(int i, void *ctx)
{
    const Fill *f = ctx;
    Store *s = f->to;
    int left = (s->x0 + i % s->w) * TILE, top = (s->y0 + i / s->w) * TILE;
    u8 *mask = NULL;
    for (int k = 0; k < f->n; k++) {
        const Put *p = &f->put[k];
        int x0 = imax(p->x0, left), y0 = imax(p->y0, top), x1 = imin(p->x1, left + TILE), y1 = imin(p->y1, top + TILE);
        if (x0 >= x1 || y0 >= y1) continue;
        if (!mask) mask = mem_alloc(TILE * TILE);
        Mask m = { mask + (y0 - top) * TILE + (x0 - left), x1 - x0, y1 - y0, TILE };
        raster_fill(&p->s->path, 1, 1, (float)(p->x - x0), (float)(p->y - y0), m);
    }
    Block *b = mask ? block_new() : NULL;
    if (b) {
        u32 r = f->color >> 16 & 255, g = f->color >> 8 & 255, bl = f->color & 255;
        for (int k = 0; k < TILE * TILE; k++) {
            u32 a = mask[k];
            if (a) b->px[k] = a << 24 | (r * a + 127) / 255 << 16 | (g * a + 127) / 255 << 8 | (bl * a + 127) / 255;
        }
        s->at[i] = b;
    }
    mem_free(mask);
    retouch_draw(f->over, f->overs, s, i);
}

static int by_glyph(const void *a, const void *b)
{
    const Letter *p = &((const Shape *)a)->l, *q = &((const Shape *)b)->l;
    if (p->form != q->form) return (uintptr_t)p->form < (uintptr_t)q->form ? -1 : 1;
    if (p->glyph != q->glyph) return p->glyph - q->glyph;
    if (p->font != q->font) return p->font - q->font;
    if (p->k != q->k) return p->k < q->k ? -1 : 1;
    if (p->c != q->c) return p->c < q->c ? -1 : 1;
    return (p->s > q->s) - (p->s < q->s);
}

/* only: nothing out of that box is wanted. Without it, all of them, over a canvas of tw by th tiles. */
static Store *draw(const Project *p, const Origin *o, int tw, int th, const int *only)
{
    Faces f;
    if (!letters_faces(p, o, &f)) return NULL;
    const double *m = o->m;
    Typeset t;
    typeset(f.v, f.n, o, &t);
    /* each letter once, however many times it is used */
    Shape *shape = mem_alloc((size_t)(t.letter.n + 1) * sizeof *shape);
    int n = 0;
    bool bends = affine_bends(m);
    for (int i = 0; i < t.letter.n; i++) shape[i] = (Shape){ .l = t.letter.v[i] };
    if (bends) n = t.letter.n;
    else qsort(shape, (size_t)t.letter.n, sizeof *shape, by_glyph);
    for (int i = 0; i < t.letter.n && !bends; i++) if (!n || by_glyph(&shape[n - 1], &shape[i])) shape[n++] = shape[i];
    jobs_for(n, cut, &(Cutting){ f.v, shape, o });
    Put *put = mem_alloc((size_t)(t.letter.n + 1) * sizeof *put);
    int puts = 0, box[4] = { 0, 0, tw * TILE, th * TILE };
    for (int i = 0; i < t.letter.n; i++) {
        const Letter *l = &t.letter.v[i];
        const Shape *s = bends ? &shape[i] : bsearch(&(Shape){ .l = *l }, shape, (size_t)n, sizeof *shape, by_glyph);
        if (!s->path.pt.n) continue;
        Put q = { .s = s };
        if (!affine_at(m, l->x, l->y, &q.x, &q.y)) continue;
        /* what is far away is not kept: nobody will come to see it */
        const double most = only ? 1e9 : 4 * CANVAS_MOST;
        if (q.x + s->box[2] < -most || q.x + s->box[0] > most || q.y + s->box[3] < -most || q.y + s->box[1] > most) continue;
        if (only && (q.x + s->box[2] < only[0] || q.x + s->box[0] > only[2] || q.y + s->box[3] < only[1] || q.y + s->box[1] > only[3])) continue;
        q.x0 = (int)floor(q.x + s->box[0]); q.y0 = (int)floor(q.y + s->box[1]);
        q.x1 = (int)ceil(q.x + s->box[2]); q.y1 = (int)ceil(q.y + s->box[3]);
        box[0] = imin(box[0], imax(q.x0, -CANVAS_MOST)); box[1] = imin(box[1], imax(q.y0, -CANVAS_MOST));
        box[2] = imax(box[2], imin(q.x1, 2 * CANVAS_MOST)); box[3] = imax(box[3], imin(q.y1, 2 * CANVAS_MOST));
        put[puts++] = q;
    }
    Placed *over = mem_alloc((size_t)(o->touches + 1) * sizeof *over);
    int overs = 0;
    for (int i = 0; i < o->touches; i++) {
        const Letter *l = retouch_letter(&t, o->touch[i].at);
        if (!l || !retouch_place(o->touch[i].r, l, f.v, o, &over[overs])) continue;
        const int *b = over[overs++].box;
        box[0] = imin(box[0], imax(b[0], -CANVAS_MOST)); box[1] = imin(box[1], imax(b[1], -CANVAS_MOST));
        box[2] = imax(box[2], imin(b[2], 2 * CANVAS_MOST)); box[3] = imax(box[3], imin(b[3], 2 * CANVAS_MOST));
    }
    if (only) memcpy(box, only, sizeof box);
    int x0 = (int)floor(box[0] / (double)TILE), y0 = (int)floor(box[1] / (double)TILE);
    int x1 = (int)ceil(box[2] / (double)TILE), y1 = (int)ceil(box[3] / (double)TILE);
    Store *s = store_new(x0, y0, x1 - x0, y1 - y0);
    if (puts || overs) jobs_for(s->w * s->h, fill, &(Fill){ s, put, puts, o->color, over, overs });
    mem_free(over);
    for (int i = 0; i < n; i++) path_free(&shape[i].path);
    mem_free(shape);
    mem_free(put);
    typeset_free(&t);
    letters_leave(&f);
    return s;
}

Store *letters_draw(const Project *p, const Origin *o, int tw, int th) { return draw(p, o, tw, th, NULL); }
Store *letters_part(const Project *p, const Origin *o, const int box[4]) { return draw(p, o, 0, 0, box); }

Form *letters_form(const Project *p, const Origin *o, u32 cp)
{
    Faces all;
    if (!letters_faces(p, o, &all)) return NULL;
    const Font *font = all.v[0];
    int g = font_glyph(font, cp);
    for (int i = 1; i < all.n && !g; i++) if (all.v[i] && (g = font_glyph(all.v[i], cp)) != 0) font = all.v[i];
    double k = 1. / font_units(font);
    float box[4];
    Path path = { .keep = true };
    path_reset(&path, 1);
    Form *f = form_new(NULL);
    if (font_outline(font, g, &path, box)) form_take(f, &path, k, -k, 0, 0);
    f->cp = cp;
    f->advance = font_advance(font, g) * k;
    path_free(&path);
    letters_leave(&all);
    return f;
}

bool letters_outline(const Project *p, const Origin *o, const double m[9], Path *out)
{
    Faces f;
    if (!letters_faces(p, o, &f)) return false;
    bool bends = affine_bends(m);
    Typeset t;
    typeset(f.v, f.n, o, &t);
    Path one = { .keep = true };
    for (int i = 0; i < t.letter.n; i++) {
        const Letter *l = &t.letter.v[i];
        const Font *font = f.v[l->font];
        double k = l->form ? 1 : 1. / font_units(font), up = l->form ? k : -k, x, y;
        float box[4];
        path_reset(&one, (float)(.02 / fmax(l->k * k * fmax(hypot(m[0], m[3]), hypot(m[1], m[4])), 1e-9)));
        if (l->form) form_outline(l->form, &one);
        else if (!font_outline(font, l->glyph, &one, box)) continue;
        #define TO(q) (letter_place(l, (q).x * k, (q).y * up, &x, &y), affine_at(m, x, y, &x, &y) ? (Pt){ (float)x, (float)y } : (Pt){ 0, 0 })
        for (int q = 0; bends && q < one.sub.n; q++) {
            for (int j = 0; j < one.sub.v[q].n; j++) {
                Pt a = TO(one.pt.v[one.sub.v[q].first + j]);
                if (j) path_line(out, a.x, a.y); else path_move(out, a.x, a.y);
            }
            path_close(out);
        }
        for (int q = 0; !bends && q < one.piece.n; q++) {
            const PathPiece *s = &one.piece.v[q];
            Pt a = TO(s->p[0]), b = TO(s->p[1]), c = TO(s->p[2]);
            if (s->kind == 'M') path_move(out, c.x, c.y);
            else if (s->kind == 'L') path_line(out, c.x, c.y);
            else if (s->kind == 'C') path_cubic(out, a.x, a.y, b.x, b.y, c.x, c.y);
            else path_close(out);
        }
        #undef TO
    }
    path_free(&one);
    typeset_free(&t);
    letters_leave(&f);
    return true;
}