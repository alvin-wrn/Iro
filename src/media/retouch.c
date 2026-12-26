#include "media/retouch.h"
#include "doc/transform.h"
#include "jobs/jobs.h"

const Letter *retouch_letter(const Typeset *t, int at)
{
    int a = 0, b = t->letter.n;
    while (a < b) { int m = (a + b) / 2; if (t->letter.v[m].at < at) a = m + 1; else b = m; }
    return a < t->letter.n && t->letter.v[a].at == at ? &t->letter.v[a] : NULL;
}

/* Where the letter has ink, in sizes and with y down. */
static void ink_box(const Font *f, const Letter *l, double box[4])
{
    if (l->form) { form_box(l->form, box); return; }
    Path p = { 0 };
    float b[4];
    double k = 1. / font_units(f);
    path_reset(&p, 100);
    bool some = font_outline(f, l->glyph, &p, b) && b[2] > b[0] && b[3] > b[1];
    path_free(&p);
    memset(box, 0, 4 * sizeof *box);
    if (some) { box[0] = b[0] * k; box[1] = -b[3] * k; box[2] = b[2] * k; box[3] = -b[1] * k; }
}

/* From the letter, in sizes, to the canvas. */
static Affine letter_to_canvas(const Letter *l, const Origin *o)
{
    Affine m;
    const double s[9] = { l->k * l->c, -l->k * l->s, l->x, l->k * l->s, l->k * l->c, l->y };
    memcpy(m.m, o->m, sizeof m.m);
    return affine_after(&m, s);
}

bool retouch_place(const Retouch *r, const Letter *l, const Font *const *f, const Origin *o, Placed *out)
{
    double now[4];
    const double *b = r->box;
    Affine in = { { 1, 0, 0, 0, 1, 0 } }, to = letter_to_canvas(l, o);
    ink_box(f[l->font], l, now);
    /* another font, or another letter: it goes where this one has its ink */
    if (b[2] > b[0] && b[3] > b[1] && now[2] > now[0] && (fabs(b[0] - now[0]) + fabs(b[1] - now[1]) + fabs(b[2] - now[2]) + fabs(b[3] - now[3])) > 1e-6) {
        in.m[0] = (now[2] - now[0]) / (b[2] - b[0]);
        in.m[4] = (now[3] - now[1]) / (b[3] - b[1]);
        in.m[2] = now[0] - b[0] * in.m[0];
        in.m[5] = now[1] - b[1] * in.m[4];
    }
    to = affine_after(&to, in.m);
    to = affine_after(&to, r->m);
    Affine back;
    if (!affine_invert(&to, &back)) return false;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (int i = 0; i < 4; i++) {
        double x = i & 1 ? r->w : 0, y = i >> 1 ? r->h : 0, u, v;
        if (!affine_at(to.m, x, y, &u, &v)) return false;
        x0 = fmin(x0, u); x1 = fmax(x1, u);
        y0 = fmin(y0, v); y1 = fmax(y1, v);
    }
    const double most = 4 * CANVAS_MOST;
    if (!(x1 > -most && y1 > -most && x0 < most && y0 < most)) return false;
    *out = (Placed){ .r = r };
    memcpy(out->back, back.m, sizeof out->back);
    out->dx = (int)floor(to.m[2] + .5);
    out->dy = (int)floor(to.m[5] + .5);
    out->exact = !affine_bends(to.m) && fabs(to.m[0] - 1) * r->w < .01 && fabs(to.m[4] - 1) * r->h < .01 && fabs(to.m[1]) * r->h < .01 && fabs(to.m[3]) * r->w < .01
        && fabs(to.m[2] - out->dx) < .02 && fabs(to.m[5] - out->dy) < .02;
    double most_ = 0;
    for (int i = 0; i < 4; i++) {
        double u, v;
        if (!affine_at(to.m, i & 1 ? r->w : 0, i >> 1 ? r->h : 0, &u, &v)) continue;
        Affine there = affine_near(back.m, u, v);
        most_ = fmax(most_, fmax(hypot(there.m[0], there.m[3]), hypot(there.m[1], there.m[4])));
    }
    out->fine = iclamp((int)ceil(most_ - .25), 1, 8);
    if (out->exact) { out->box[0] = out->dx; out->box[1] = out->dy; out->box[2] = out->dx + r->w; out->box[3] = out->dy + r->h; }
    else { out->box[0] = (int)floor(fmax(x0, -most)); out->box[1] = (int)floor(fmax(y0, -most)); out->box[2] = (int)ceil(fmin(x1, most)); out->box[3] = (int)ceil(fmin(y1, most)); }
    return true;
}

/* Does that place belong to this letter? Each one is of a single letter, whatever its size, so
   that what was painted across several has no seams. */
static bool owns(const Retouch *r, double x, double y)
{
    int ix = (int)floor(x), iy = (int)floor(y);
    return ix >= 0 && iy >= 0 && ix < r->w && iy < r->h && r->mine[iy * r->w + ix];
}

/* Adds to sum what there is at a place of it: BGRA and what is kept, up to 255. */
static void look(const Retouch *r, double x, double y, float sum[5])
{
    x -= .5;
    y -= .5;
    int x0 = (int)floor(x), y0 = (int)floor(y);
    float fx = (float)(x - x0), fy = (float)(y - y0);
    for (int k = 0; k < 4; k++) {
        int at = iclamp(y0 + (k >> 1), 0, r->h - 1) * r->w + iclamp(x0 + (k & 1), 0, r->w - 1);
        float w = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy);
        for (int c = 0; c < 4; c++) sum[c] += (float)(r->paint[at] >> 8 * c & 255) * w;
        sum[4] += (float)r->keep[at] * w;
    }
}

static u32 over(u32 under, const float s[5], float k)
{
    u32 v = 0, a = 0;
    for (int c = 3; c >= 0; c--) {
        u32 n = (u32)fmin2(255, (float)(under >> 8 * c & 255) * s[4] * k / 255 + s[c] * k + .5f);
        if (c == 3) a = n;
        v |= (n < a ? n : a) << 8 * c;
    }
    return v;
}

void retouch_draw(const Placed *list, int n, Store *s, int tile)
{
    int left = (s->x0 + tile % s->w) * TILE, top = (s->y0 + tile / s->w) * TILE;
    for (int i = 0; i < n; i++) {
        const Placed *p = &list[i];
        const Retouch *r = p->r;
        const double *m = p->back;
        int x0 = imax(p->box[0], left), y0 = imax(p->box[1], top), x1 = imin(p->box[2], left + TILE), y1 = imin(p->box[3], top + TILE);
        if (x0 >= x1 || y0 >= y1) continue;
        if (!s->at[tile] && !(s->at[tile] = block_new())) return;
        for (int y = y0; y < y1; y++) {
            u32 *o = s->at[tile]->px + (y - top) * TILE - left;
            for (int x = x0; x < x1; x++) {
                float sum[5] = { 0 };
                if (p->exact) {
                    int at = (y - p->dy) * r->w + x - p->dx;
                    if (!r->mine[at] || (r->keep[at] == 255 && !r->paint[at])) continue;
                    for (int c = 0; c < 4; c++) sum[c] = (float)(r->paint[at] >> 8 * c & 255);
                    sum[4] = r->keep[at];
                    o[x] = over(o[x], sum, 1);
                    continue;
                }
                double a, b;
                if (!affine_at(m, x + .5, y + .5, &a, &b) || !owns(r, a, b)) continue;
                for (int q = 0; q < p->fine * p->fine; q++) {
                    double u = x + (q % p->fine + .5) / p->fine, v = y + (q / p->fine + .5) / p->fine;
                    if (affine_at(m, u, v, &a, &b)) look(r, a, b, sum);
                }
                o[x] = over(o[x], sum, 1.f / (float)(p->fine * p->fine));
            }
        }
    }
}

/* ---- from a stroke ---- */

bool retouch_can(const Project *p, const Origin *o)
{
    Faces f;
    if (!letters_faces(p, o, &f)) return false;
    Typeset t;
    typeset(f.v, f.n, o, &t);
    bool some = t.letter.n > 0;
    typeset_free(&t);
    letters_leave(&f);
    return some;
}

typedef struct { int first, n; double y, up, down; } Row;           /* a line with letters */
typedef struct {
    const Ink *ink;
    const Typeset *t;
    const Font *const *font;
    const Origin *o;
    Affine back;
    Row *row;
    int rows;
    int **who;                          /* for each tile, the letter of each pixel, or -1 */
    int x0, y0, w, h, *grid;            /* where the tile of each place is in ink, or -1 */
    int (*box)[4];                      /* of each letter, in the canvas */
    int *letter;                        /* those that were touched */
    Retouch **made;
} Take;

static void whose(int i, void *ctx)
{
    const Take *t = ctx;
    const Inked *in = &t->ink->v[i];
    const double *m = t->back.m;
    int *who = t->who[i];
    for (int k = 0; k < TILE * TILE; k++) {
        who[k] = -1;
        if (!in->cover[k]) continue;
        double x = in->tx * TILE + k % TILE + .5, y = in->ty * TILE + k / TILE + .5, u, v;
        if (!affine_at(m, x, y, &u, &v)) continue;
        typeset_from(t->t, u, v, &u, &v);
        int r = 0;
        while (r + 1 < t->rows && v > (t->row[r].y + t->row[r].down + t->row[r + 1].y - t->row[r + 1].up) / 2) r++;
        const Letter *l = t->t->letter.v + t->row[r].first;
        int a = 0, b = t->row[r].n - 1;
        while (a < b) { int q = (a + b + 1) / 2; if (l[q].flat <= u) a = q; else b = q - 1; }
        who[k] = t->row[r].first + a;
    }
}

/* How much of it the stroke covers there, of 255. */
static u32 covered(const Take *t, int x, int y, int *letter)
{
    int tx = (x >> 8) - t->x0, ty = (y >> 8) - t->y0, i = tx < 0 || ty < 0 || tx >= t->w || ty >= t->h ? -1 : t->grid[ty * t->w + tx], at = (y & 255) * TILE + (x & 255);
    *letter = -1;
    if (i < 0) return 0;
    const Inked *in = &t->ink->v[i];
    *letter = t->who[i][at];
    float k = (float)in->cover[at] / 65535 * t->ink->opacity;
    if (in->was) k *= (float)(in->was[at] >> 24) / 255;
    return (u32)(k * 255 + .5f);
}

static void make(int i, void *ctx)
{
    const Take *t = ctx;
    int id = t->letter[i], x0 = t->box[id][0] - 1, y0 = t->box[id][1] - 1;
    const Letter *l = &t->t->letter.v[id];
    Retouch *r = retouch_new(t->box[id][2] + 1 - x0, t->box[id][3] + 1 - y0);
    if (!r) return;
    for (int y = 0; y < r->h; y++) for (int x = 0; x < r->w; x++) {
        int who, at = y * r->w + x;
        u32 k = covered(t, x + x0, y + y0, &who), v = 0;
        r->mine[at] = who == id;
        r->keep[at] = (u8)(255 - k);
        for (int c = 0; c < 4 && !t->ink->erase; c++) v |= ((t->ink->color >> 8 * c & 255) * k + 127) / 255 << 8 * c;
        r->paint[at] = v;
    }
    Affine to = letter_to_canvas(l, t->o), back;
    if (!affine_invert(&to, &back)) { retouch_free(r); return; }
    const double from[9] = { 1, 0, x0, 0, 1, y0 };
    back = affine_after(&back, from);
    memcpy(r->m, back.m, sizeof r->m);
    ink_box(t->font[l->font], l, r->box);
    t->made[i] = r;
}

/* Both as one, when they are of the same size and pixels fall in the same place. NULL when not. */
static Retouch *join(const Take *t, const Retouch *a, const Retouch *b, const Letter *l)
{
    Placed p, q;
    if (!retouch_place(a, l, t->font, t->o, &p) || !p.exact || !retouch_place(b, l, t->font, t->o, &q) || !q.exact) return NULL;
    int x0 = imin(p.box[0], q.box[0]), y0 = imin(p.box[1], q.box[1]), w = imax(p.box[2], q.box[2]) - x0, h = imax(p.box[3], q.box[3]) - y0;
    if ((i64)w * h > 4 * ((i64)a->w * a->h + (i64)b->w * b->h) + 65536) return NULL;
    Retouch *r = retouch_new(w, h);
    if (!r) return NULL;
    memcpy(r->box, b->box, sizeof r->box);
    const double from[9] = { 1, 0, x0 - q.dx, 0, 1, y0 - q.dy };
    Affine m;
    memcpy(m.m, b->m, sizeof m.m);
    m = affine_after(&m, from);
    memcpy(r->m, m.m, sizeof r->m);
    for (int k = 0; k < 2; k++) {
        const Retouch *s = k ? b : a;
        const Placed *at = k ? &q : &p;
        for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w; x++) {
            int from_ = y * s->w + x, to = (y + at->dy - y0) * w + x + at->dx - x0;
            float sum[5];
            for (int c = 0; c < 4; c++) sum[c] = (float)(s->paint[from_] >> 8 * c & 255);
            sum[4] = s->keep[from_];
            r->paint[to] = over(r->paint[to], sum, 1);
            r->keep[to] = (u8)((r->keep[to] * s->keep[from_] + 127) / 255);
            r->mine[to] |= s->mine[from_];
        }
    }
    return r;
}

Origin *retouch_take(const Project *p, const Origin *o, const Ink *ink)
{
    Take t = { .ink = ink, .o = o };
    Affine m;
    Typeset set;
    Faces face;
    memcpy(m.m, o->m, sizeof m.m);
    if (!ink->n || !letters_faces(p, o, &face)) return NULL;
    t.font = face.v;
    typeset(face.v, face.n, o, &set);
    if (!set.letter.n || !affine_invert(&m, &t.back)) { typeset_free(&set); letters_leave(&face); return NULL; }
    t.t = &set;
    t.row = mem_alloc((size_t)set.letter.n * sizeof *t.row);
    for (int i = 0; i < set.letter.n; i++) {
        const Line *l = &set.line.v[set.letter.v[i].line];
        if (!i || set.letter.v[i - 1].line != set.letter.v[i].line) t.row[t.rows++] = (Row){ i, 0, l->y, l->up, l->down };
        t.row[t.rows - 1].n++;
    }
    if (t.row[t.rows - 1].y < t.row[0].y) for (int a = 0, b = t.rows - 1; a < b; a++, b--) { Row was = t.row[a]; t.row[a] = t.row[b]; t.row[b] = was; }     /* from the top */
    int x1 = t.x0 = ink->v[0].tx, y1 = t.y0 = ink->v[0].ty;
    for (int i = 0; i < ink->n; i++) {
        t.x0 = imin(t.x0, ink->v[i].tx); x1 = imax(x1, ink->v[i].tx);
        t.y0 = imin(t.y0, ink->v[i].ty); y1 = imax(y1, ink->v[i].ty);
    }
    t.w = x1 - t.x0 + 1;
    t.h = y1 - t.y0 + 1;
    t.grid = mem_alloc((size_t)t.w * (size_t)t.h * sizeof *t.grid);
    memset(t.grid, 0xFF, (size_t)t.w * (size_t)t.h * sizeof *t.grid);
    t.who = mem_alloc((size_t)ink->n * sizeof *t.who);
    for (int i = 0; i < ink->n; i++) { t.who[i] = mem_alloc(TILE * TILE * sizeof **t.who); t.grid[(ink->v[i].ty - t.y0) * t.w + ink->v[i].tx - t.x0] = i; }
    jobs_for(ink->n, whose, &t);
    /* what each letter got */
    t.box = mem_alloc((size_t)set.letter.n * sizeof *t.box);
    t.letter = mem_alloc((size_t)set.letter.n * sizeof *t.letter);
    int n = 0;
    for (int i = 0; i < ink->n; i++) for (int k = 0; k < TILE * TILE; k++) {
        int id = t.who[i][k], x = ink->v[i].tx * TILE + k % TILE, y = ink->v[i].ty * TILE + k / TILE;
        if (id < 0) continue;
        int *b = t.box[id];
        if (b[2] == b[0]) { t.letter[n++] = id; b[0] = x; b[1] = y; b[2] = x + 1; b[3] = y + 1; continue; }
        b[0] = imin(b[0], x); b[1] = imin(b[1], y);
        b[2] = imax(b[2], x + 1); b[3] = imax(b[3], y + 1);
    }
    t.made = mem_alloc((size_t)(n + 1) * sizeof *t.made);
    jobs_for(n, make, &t);
    Origin *out = NULL, like = *o;
    VEC(Touch) all = { 0 };
    for (int i = 0; i < o->touches; i++) vec_push(&all, ((Touch){ o->touch[i].at, retouch_ref(o->touch[i].r) }));
    bool any = false;
    for (int i = 0; i < n; i++) {
        const Letter *l = &set.letter.v[t.letter[i]];
        if (!t.made[i]) continue;
        any = true;
        int last = all.n - 1;
        while (last >= 0 && all.v[last].at != l->at) last--;
        Retouch *both = last < 0 ? NULL : join(&t, all.v[last].r, t.made[i], l);
        if (both) { retouch_free(all.v[last].r); all.v[last].r = both; retouch_free(t.made[i]); }
        else vec_push(&all, ((Touch){ l->at, t.made[i] }));
    }
    like.touch = all.v;
    like.touches = all.n;
    if (any) out = origin_new(&like, NULL);
    for (int i = 0; i < all.n; i++) retouch_free(all.v[i].r);
    vec_free(&all);
    for (int i = 0; i < ink->n; i++) mem_free(t.who[i]);
    mem_free(t.who); mem_free(t.grid); mem_free(t.row); mem_free(t.box); mem_free(t.letter); mem_free(t.made);
    typeset_free(&set);
    letters_leave(&face);
    return out;
}
