#include "fx/work.h"

#define SOLID 96                        /* of 255: thinner than this does not join two of them */
#define MANY 3000                       /* with more, nobody looks for their dots */

static int root(int *up, int i)
{
    while (up[i] != i) i = up[i] = up[up[i]];
    return i;
}

static void join(int *up, int a, int b)
{
    a = root(up, a);
    b = root(up, b);
    if (a < b) up[b] = a; else up[a] = b;
}

typedef struct { int x0, y0, x1, y1; } Box;

/* The dot of an i and the accent of an e go with their letter: something low that is right
   over or under something much taller. */
static int owner(const Box *b, int n, int i)
{
    int best = i, h = b[i].y1 - b[i].y0, w = b[i].x1 - b[i].x0, mid = (b[i].x0 + b[i].x1) / 2;
    float least = 1e9f;
    for (int k = 0; k < n; k++) {
        int H = b[k].y1 - b[k].y0, W = b[k].x1 - b[k].x0, gap = imax(b[k].y0 - b[i].y1, b[i].y0 - b[k].y1);
        if (k == i || gap < 0 || (float)h > .45f * (float)H || (float)w > fmax2(1.3f * (float)W, .7f * (float)H) || (float)gap > .3f * (float)H) continue;
        if (mid < b[k].x0 - W / 4 || mid > b[k].x1 + W / 4 || (float)gap >= least) continue;
        least = (float)gap;
        best = k;
    }
    return best;
}

Islands *islands_new(const Store *s, const int shape[4])
{
    int w = shape[2] - shape[0], h = shape[3] - shape[1], n = 1, last = 0;
    Islands *o = mem_alloc(sizeof *o);
    *o = (Islands){ .x = shape[0], .y = shape[1], .w = w, .h = h, .label = calloc((size_t)w * (size_t)h, sizeof *o->label) };
    VEC(int) up = { 0 };
    if (!o->label) { mem_free(o); return NULL; }
    vec_push(&up, 0);
    for (int y = 0; y < h; y++) {
        int *row = o->label + (size_t)y * (size_t)w;
        for (int x = 0; x < w;) {
            int cx = x + o->x, cy = y + o->y, to = imin(w, x + TILE - (cx & (TILE - 1)));
            const Block *b = store_get(s, cx >> 8, cy >> 8);
            for (; x < to; x++, cx++) {
                if (!b || b->px[(cy & 255) * TILE + (cx & 255)] >> 24 < SOLID) continue;
                int l = x ? row[x - 1] : 0;
                for (int k = -1; y && k < 2; k++) {
                    int q = x + k >= 0 && x + k < w ? row[x + k - w] : 0;
                    if (q && l && q != l) join(up.v, q, l);
                    if (q) l = q;
                }
                if (!l) { l = n++; vec_push(&up, l); }
                row[x] = l;
            }
        }
    }
    /* one number for all that touch: the first of them has the lowest */
    int *number = mem_alloc((size_t)n * sizeof *number);
    for (int i = 1; i < n; i++) { int r = root(up.v, i); number[i] = r == i ? ++last : number[r]; }
    vec_free(&up);
    Box *box = mem_alloc((size_t)(last + 1) * sizeof *box);
    int *of = mem_alloc((size_t)(last + 1) * sizeof *of);
    for (int i = 0; i < last; i++) box[i] = (Box){ w, h, 0, 0 };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int *l = o->label + (size_t)y * (size_t)w + x;
        if (!*l) continue;
        Box *b = &box[(*l = number[*l]) - 1];
        b->x0 = imin(b->x0, x); b->y0 = imin(b->y0, y); b->x1 = imax(b->x1, x + 1); b->y1 = imax(b->y1, y + 1);
    }
    for (int i = 0; i < last; i++) of[i] = last <= MANY ? owner(box, last, i) : i;
    for (int i = 0; i < last; i++) while (of[of[i]] != of[i]) of[i] = of[of[i]];        /* always to a taller one: it ends */
    for (int i = 0; i < last; i++) if (of[i] != i) {
        Box *b = &box[of[i]];
        b->x0 = imin(b->x0, box[i].x0); b->y0 = imin(b->y0, box[i].y0); b->x1 = imax(b->x1, box[i].x1); b->y1 = imax(b->y1, box[i].y1);
    }
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) if (o->label[i]) o->label[i] = of[o->label[i] - 1] + 1;
    o->n = last;
    o->box = mem_alloc((size_t)(last + 1) * sizeof *o->box);
    for (int i = 0; i < last; i++) {
        o->box[i][0] = (float)(box[i].x0 + box[i].x1) / 2 + (float)o->x;
        o->box[i][1] = (float)(box[i].y0 + box[i].y1) / 2 + (float)o->y;
        o->box[i][2] = (float)(box[i].x1 - box[i].x0) / 2;
        o->box[i][3] = (float)(box[i].y1 - box[i].y0) / 2;
    }
    mem_free(number);
    mem_free(box);
    mem_free(of);
    return o;
}
void islands_free(Islands *s)
{
    if (!s) return;
    free(s->label);
    mem_free(s->box);
    mem_free(s);
}
