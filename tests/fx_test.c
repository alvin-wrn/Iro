/* Effects, and what ties layers together. What is seen has to be the same as if it
   were all made again, whatever was done to the pixels in between. */
#include "core/str.h"
#include "doc/compose.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "doc/fill.h"
#include "doc/halo.h"
#include "files/effects_json.h"
#include "files/project_file.h"
#include "fx/fx.h"
#include "fx/halo_map.h"
#include "fx/work.h"
#include "jobs/jobs.h"
#include "media/fonts.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static const char *why_not;
static void refused(const char *why) { why_not = why; }
static const Canvas *now(void) { paint_wait(); jobs_drain_ui(); return project_canvas(); }
static const Layer *nth(int i) { return &now()->layer.v[i]; }
static u32 pixel(const Store *s, int x, int y) { const Block *b = store_get(s, x >> 8, y >> 8); return b ? b->px[(y & 255) * TILE + (x & 255)] : 0; }

/* The most any channel differs, in the canvas. */
static int apart(const Store *a, const Store *b, int w, int h)
{
    int most = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        u32 p = pixel(a, x, y), q = pixel(b, x, y);
        for (int k = 0; p != q && k < 32; k += 8) most = imax(most, abs((int)(p >> k & 255) - (int)(q >> k & 255)));
    }
    return most;
}

/* Is what is seen what its pixels and its effects give? */
static bool fresh(const Canvas *c, const Layer *l)
{
    if (!effects_work(l->fx)) return !l->shown;
    Store *s = fx_render(l->store, l->fx, c->tw, c->th, NULL);
    int d = l->shown ? apart(s, l->shown, c->w, c->h) : 999;
    const Store *a = s->under, *b = l->shown ? l->shown->under : NULL;
    for (; a && b; a = a->under, b = b->under) d = imax(d, apart(a, b, c->w, c->h));
    if (a || b) d = 999;
    store_free(s);
    if (d > 1) printf("fx       what is seen is %d apart\n", d);
    return d <= 1;
}

static void blurs(void)
{
    static const float sigma[] = { .3f, .5f, 1, 1.7f, 8, 40 };
    enum { N = 601 };
    float *p = mem_alloc(N * N * sizeof *p);
    for (int i = 0; i < COUNT(sigma); i++) {
        memset(p, 0, N * N * sizeof *p);
        p[N / 2 * N + N / 2] = 1;
        fx_blur(p, N, N, 1, sigma[i]);
        double sum = 0, vx = 0, vy = 0;
        int far_ = 0;
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            double v = p[y * N + x], dx = x - N / 2, dy = y - N / 2;
            if (fabs(v) < 1e-6 / fmax(1, sigma[i] * sigma[i] / 16)) continue;           /* what is left of adding and taking away, far from it */
            sum += v; vx += v * dx * dx; vy += v * dy * dy;
            if (v > 1e-7) far_ = imax(far_, (int)fmax(fabs(dx), fabs(dy)));
        }
        CHECK(fabs(sum - 1) < 1e-3 && fabs(sqrt(vx) - sigma[i]) < .02 * sigma[i] && fabs(sqrt(vy) - sigma[i]) < .02 * sigma[i]);
        CHECK(far_ <= fx_blur_reach(sigma[i]));
    }
    /* wider: against looking at all of them */
    enum { M = 90 };
    float a[M * M] = { 0 }, b[M * M];
    u32 r = 5;
    for (int i = 0; i < 12; i++) { r = r * 1664525 + 1013904223; a[(r >> 8) % (M * M)] = i & 1 ? 1 : .5f; }
    fx_grow(a, b, M, M, 7.5f);
    float worst = 0;
    for (int y = 0; y < M; y++) for (int x = 0; x < M; x++) {
        double least = 1e9;
        float edge = 1;
        for (int j = 0; j < M; j++) for (int i = 0; i < M; i++) if (a[j * M + i] > 0) {
            double d = hypot(i - x, j - y);
            if (d < least) { least = d; edge = a[j * M + i]; }
        }
        float want = fclamp(7.5f + edge - (float)least, 0, 1), d = fabsf(want - b[y * M + x]);
        if (d > .51f) worst = fmax2(worst, d);         /* two as close with another edge: either is right */
    }
    CHECK(worst == 0);
    mem_free(p);
}

static Store *square(int x0, int y0, int x1, int y1, u32 color)
{
    Store *s = store_new(0, 0, 4, 4);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        Block **b = &s->at[store_index(s, x >> 8, y >> 8)];
        if (!*b) *b = block_new();
        (*b)->px[(y & 255) * TILE + (x & 255)] = color;
    }
    return s;
}

static void kinds(void)
{
    Store *s = square(300, 300, 500, 400, 0xFF808080);
    Effects *e = effects_new(NULL);
    e->n = 1;
    e->v[0] = halo_preset(3);                           /* outline */
    for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) e->v[0].v[k] = 10;
    e->v[0].point[0].color = 0xFFFF0000;
    Store *o = fx_render(s, e, 4, 4, NULL);
    CHECK(pixel(o, 291, 350) == 0xFFFF0000 && pixel(o, 288, 350) == 0 && pixel(o, 509, 350) == 0xFFFF0000 && pixel(o, 511, 350) == 0 && pixel(o, 400, 350) == 0xFF808080);
    CHECK(pixel(o, 292, 292) >> 24 == 0);               /* round at the corner */
    store_free(o);
    e->v[0].v[HALO_INSIDE] = 1;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK(pixel(o, 299, 350) == 0 && pixel(o, 301, 350) == 0xFFFF0000 && pixel(o, 309, 350) == 0xFFFF0000 && pixel(o, 311, 350) == 0xFF808080);
    store_free(o);

    /* with no length and somewhere else it is a copy of the shape */
    e->v[0].v[HALO_INSIDE] = 0;
    for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) e->v[0].v[k] = 0;
    e->v[0].v[HALO_X] = 40;
    e->v[0].v[HALO_Y] = -20;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK(pixel(o, 539, 350) == 0xFFFF0000 && pixel(o, 540, 350) == 0 && pixel(o, 299, 350) == 0 && pixel(o, 499, 350) == 0xFF808080 && pixel(o, 450, 419) == 0xFFFF0000 && pixel(o, 450, 420) == 0);
    store_free(o);

    /* each side as long as it says, and of its own colour */
    e->v[0] = halo_preset(3);
    halo_set_even(&e->v[0], EVEN_NONE);
    e->v[0].points = 0;
    halo_add(&e->v[0], (HaloPoint){ .5f, 0, 0xFFFF0000, 0 });
    halo_add(&e->v[0], (HaloPoint){ -.5f, 0, 0xFF0000FF, 0 });
    halo_length(&e->v[0], HALO_RIGHT, 60);
    halo_length(&e->v[0], HALO_LEFT, 20);
    halo_length(&e->v[0], HALO_UP, 0);
    halo_length(&e->v[0], HALO_DOWN, 0);
    o = fx_render(s, e, 4, 4, NULL);
    CHECK(pixel(o, 530, 350) == 0xFFFF0000 && pixel(o, 558, 350) >> 24 == 255 && pixel(o, 561, 350) == 0);
    CHECK(pixel(o, 289, 350) == 0xFF0000FF && pixel(o, 281, 350) >> 24 == 255 && pixel(o, 278, 350) == 0 && pixel(o, 400, 290) == 0);
    store_free(o);

    /* of all of it, or of each piece: between the two of them it is the right of one, or the middle of both */
    Store *two = square(200, 300, 300, 400, 0xFF808080), *more = square(500, 300, 600, 400, 0xFF808080);
    for (int i = 0; i < 16; i++) if (!two->at[i]) two->at[i] = block_ref(more->at[i]); else if (more->at[i]) for (int k = 0; k < TILE * TILE; k++) two->at[i]->px[k] |= more->at[i]->px[k];
    for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) e->v[0].v[k] = 60;
    o = fx_render(two, e, 4, 4, NULL);
    CHECK((pixel(o, 330, 350) & 255) > (pixel(o, 330, 350) >> 16 & 255) + 20 && (pixel(o, 469, 350) >> 16 & 255) > (pixel(o, 469, 350) & 255) + 20);
    store_free(o);
    e->v[0].v[HALO_ISLANDS] = 1;
    o = fx_render(two, e, 4, 4, NULL);
    CHECK(pixel(o, 330, 350) == 0xFFFF0000 && pixel(o, 469, 350) == 0xFF0000FF && pixel(o, 169, 350) == 0xFF0000FF && pixel(o, 630, 350) == 0xFFFF0000);
    store_free(o);
    const int box[4] = { 200, 300, 600, 400 };
    Islands *is = islands_new(two, box);
    CHECK(is->n == 2 && is->box[0][0] == 250 && is->box[1][0] == 550 && is->box[0][3] == 50);
    islands_free(is);
    store_free(two);
    store_free(more);

    /* the light: next to a straight edge it changes nothing; it goes around a corner, and in a hollow there is less */
    {
        e->v[0] = halo_preset(0);
        e->v[0].v[HALO_Y] = 0;
        for (int k = HALO_RIGHT; k <= HALO_DOWN; k++) e->v[0].v[k] = 40;
        Store *hard, *lit, *big = square(200, 200, 700, 700, 0xFF808080), *hole;
        for (int inside = 0; inside < 2; inside++) for (int size = 100; size <= 300; size += 200) {
            e->v[0].v[HALO_INSIDE] = (float)inside;
            e->v[0].v[HALO_LIGHT] = (float)size;
            e->v[0].v[HALO_TIPS] = e->v[0].v[HALO_HOLLOWS] = 0;
            hard = fx_render(big, e, 4, 4, NULL);
            e->v[0].v[HALO_TIPS] = e->v[0].v[HALO_HOLLOWS] = 100;
            lit = fx_render(big, e, 4, 4, NULL);
            int most = 0;
            for (int i = 1; i < 40; i++) for (int q = 0; q < 24; q += 8) most = imax(most, abs((int)(pixel(hard, inside ? 199 + i : 200 - i, 450) >> (inside ? q : 24) & 255) - (int)(pixel(lit, inside ? 199 + i : 200 - i, 450) >> (inside ? q : 24) & 255)));
            CHECK(most <= 2);
            if (!inside) for (int i = 1; i < 20; i++) CHECK((pixel(lit, 200 - i, 200 - i) >> 24) + 3 < pixel(hard, 200 - i, 200 - i) >> 24 && pixel(lit, 200 - i, 200 - i) >> 24 >= pixel(lit, 199 - i, 199 - i) >> 24);
            else CHECK((pixel(lit, 215, 215) & 255) < (pixel(hard, 215, 215) & 255));       /* seen from inside, a corner is a hollow */
            store_free(hard);
            store_free(lit);
        }
        /* each one on its own: only the tips, only the hollows */
        hole = square(200, 200, 700, 450, 0xFF808080);
        Store *leg = square(200, 450, 450, 700, 0xFF808080);
        for (int i = 0; i < 16; i++) if (!hole->at[i]) hole->at[i] = block_ref(leg->at[i]); else if (leg->at[i]) for (int k = 0; k < TILE * TILE; k++) hole->at[i]->px[k] |= leg->at[i]->px[k];
        e->v[0].v[HALO_INSIDE] = 0;
        e->v[0].v[HALO_LIGHT] = 100;
        u32 at[3][2];
        for (int i = 0; i < 3; i++) {
            e->v[0].v[HALO_TIPS] = i == 1 ? 100.f : 0;
            e->v[0].v[HALO_HOLLOWS] = i == 2 ? 100.f : 0;
            lit = fx_render(hole, e, 4, 4, NULL);
            at[i][0] = pixel(lit, 705, 195) >> 24;
            at[i][1] = pixel(lit, 465, 465) >> 24;
            store_free(lit);
        }
        CHECK(at[1][0] + 10 < at[0][0] && at[1][1] == at[0][1] && at[2][0] == at[0][0] && at[2][1] > at[0][1] + 10);
        store_free(hole);
        store_free(leg);
        store_free(big);
    }

    /* light goes apart, and joins with what is under the layer */
    e->v[0] = halo_preset(3);
    e->v[0].point[0].color = 0xFF404040;
    e->v[0].v[HALO_BLEND] = BLEND_ADD;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK(o->under && o->under->how == BLEND_ADD && !o->under->under && pixel(o, 298, 350) == 0 && pixel(o->under, 298, 350) == 0xFF404040);
    Canvas *cv = canvas_make("a", 1000, 1000, 0xFF102030, "l");
    cv->layer.v[0].shown = store_ref(o);
    u32 seen;
    CHECK(compose_pick(cv, 298, 350, &seen) && seen == 0xFF506070 && compose_pick(cv, 350, 350, &seen) && seen == 0xFF808080);
    canvas_free(cv);
    Store *flat = store_flat(o);
    CHECK(!flat->under && pixel(flat, 298, 350) == 0xFF404040 && pixel(flat, 350, 350) == 0xFF808080);
    store_free(flat);
    store_free(o);
    /* colour: as it comes, nothing changes; and a cast goes away with its white */
    e->v[0] = fx_usual(FX_COLOR);
    Store *g = square(0, 0, 256, 256, 0);
    for (int i = 0; i < 65536; i++) g->at[0]->px[i] = 0xFF000000u | (u32)i * 251 % 0xFFFFFF;
    o = fx_render(g, e, 4, 4, NULL);
    CHECK(apart(g, o, 256, 256) <= 1);
    store_free(o);
    e->v[0] = fx_usual(FX_LEVELS);
    o = fx_render(g, e, 4, 4, NULL);
    CHECK(apart(g, o, 256, 256) <= 1);
    store_free(o);
    e->v[0].v[LEVELS_BLACK] = 50;
    e->v[0].v[LEVELS_WHITE] = 200;
    e->v[0].v[LEVELS_MIDDLE] = 2;
    e->v[0].v[LEVELS_DARKEST] = 10;
    e->v[0].v[LEVELS_LIGHTEST] = 240;
    for (int i = 0; i < 256; i += 5) {
        Store *q = square(0, 0, 10, 10, 0xFF000000u | (u32)i * 0x10101u);
        o = fx_render(q, e, 4, 4, NULL);
        double want = 10 + 230 * sqrt(fmin(1, fmax(0, (i - 50) / 150.)));
        CHECK(fabs((pixel(o, 5, 5) & 255) - want) <= 1);
        store_free(o);
        store_free(q);
    }
    e->v[0] = fx_usual(FX_COLOR);
    u32 cast[] = { 0xFFE8D2B0, 0xFFB8C8E6, 0xFF90A890, 0xFF503C28 };
    for (int i = 0; i < COUNT(cast); i++) {
        fx_white(cast[i], &e->v[0].v[COLOR_WARMTH], &e->v[0].v[COLOR_TINT]);
        Store *q = square(0, 0, 10, 10, cast[i]);
        o = fx_render(q, e, 4, 4, NULL);
        u32 p = pixel(o, 5, 5);
        int a = (int)(p >> 16 & 255), b = (int)(p >> 8 & 255), c = (int)(p & 255);
        CHECK(imax(a, imax(b, c)) - imin(a, imin(b, c)) <= 1);
        store_free(o);
        store_free(q);
    }
    store_free(g);
    effects_free(e);
    store_free(s);
}

/* The plane: through each point, never past them, and the same when its symmetry changes. */
static void plane(void)
{
    HaloMap *m = mem_alloc(sizeof *m);
    float o[4], q[4];
    for (int i = 0; i < HALO_PRESETS; i++) {
        Fx f = halo_preset(i);
        for (int even = 0; even < EVEN_COUNT; even++) {
            Fx g = f;
            halo_set_even(&g, (Even)even);
            Fx again = g;
            fx_tidy(&again);
            CHECK(g.points > 0 && !memcmp(&again, &g, sizeof g));
            halo_map(m, &g);
            float worst = 0, past = 0, most[4] = { 0 };
            for (int k = 0; k < g.points; k++) for (int c = 0; c < 4; c++) most[c] = fmax2(most[c], (float)(g.point[k].color >> 8 * c & 255) / 255);
            for (int k = 0; k < g.points; k++) {
                float at[4][2], a = (float)(g.point[k].color >> 24) / 255;
                for (int j = 0, n = halo_copies(&g, k, at); j < n; j++) {
                    halo_look(m, at[j][0], at[j][1], hypotf(at[j][0], at[j][1]), 1, o);
                    worst = fmax2(worst, fabsf(o[3] - a));
                }
            }
            for (int k = 0; k < 4000; k++) {
                float a = (float)k * .37f;
                halo_look(m, cosf(a), sinf(a), (float)(k % 101) / 100, 1, o);
                for (int c = 0; c < 4; c++) past = fmax2(past, fmax2(o[c] - most[c] * (c < 3 ? o[3] : 1), -o[c]));
                /* what is told to be the same at the other side is */
                if (even == EVEN_BOTH || even == EVEN_SIDES) { halo_look(m, -cosf(a), sinf(a), (float)(k % 101) / 100, 1, q); past = fmax2(past, fabsf(q[3] - o[3]) - .002f); }
                if (even == EVEN_BOTH || even == EVEN_UPDOWN) { halo_look(m, cosf(a), -sinf(a), (float)(k % 101) / 100, 1, q); past = fmax2(past, fabsf(q[3] - o[3]) - .002f); }
            }
            if (worst > .05f || past > 1e-4f) printf("fx       halo %d, %s: %.3f from its points, %.4f past them\n", i, even_ids[even], worst, past);
            CHECK(worst <= .05f && past <= 1e-4f);
        }
    }
    /* towards a green that is not seen, a red fades and turns green, in a ring as in any place */
    for (int even = 0; even < EVEN_COUNT; even++) {
        Fx f = halo_preset(3);
        f.points = 0;
        f.v[HALO_SYMMETRY] = (float)even;
        halo_add(&f, (HaloPoint){ 0, 0, 0xFFFF0000, 0 });
        halo_add(&f, (HaloPoint){ .8f, 0, 0x0000FF00, 0 });
        halo_map(m, &f);
        halo_look(m, .4f, 0, .4f, 1, o);
        CHECK(o[3] > .2f && o[3] < .8f && o[1] / o[3] > .2f && o[2] / o[3] > .2f && o[0] < .01f);
    }
    mem_free(m);
}

static int most_apart(u32 a, u32 b)
{
    int d = 0;
    for (int k = 0; k < 32; k += 8) d = imax(d, abs((int)(a >> k & 255) - (int)(b >> k & 255)));
    return d;
}

/* A point that mixes takes the colour of those around it by how opaque each one is beside the others. */
static void mixing(void)
{
    static const u32 six[6] = { 0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0xFF00FF };
    Fx f = halo_preset(3);
    f.v[HALO_SYMMETRY] = EVEN_NONE;
    f.points = 0;
    for (int i = 0; i < 6; i++) { float a = (float)i * IRO_PI / 3; f.point[f.points++] = (HaloPoint){ cosf(a), sinf(a), six[i], 0 }; }
    f.point[f.points++] = (HaloPoint){ 0, 0, 0x99123456, 1 };
    Fx g = f;
    fx_tidy(&g);
    u32 c = g.point[6].color;
    CHECK(c >> 24 == 0x99 && g.point[6].mix == 1);  /* none is seen: all count the same */
    for (int k = 0; k < 24; k += 8) CHECK(abs((int)(c >> k & 255) - 127) <= 2);
    g.point[0].color |= 0x20000000;                 /* only one is: it is that one, however little */
    fx_tidy(&g);
    CHECK(g.point[6].color == 0x99FF0000);
    g.point[2].color |= 0x60000000;                 /* and three times more of a green as near */
    fx_tidy(&g);
    CHECK(abs((int)(g.point[6].color >> 8 & 255) - 191) <= 2 && abs((int)(g.point[6].color >> 16 & 255) - 64) <= 2);
    Fx again = g;
    fx_tidy(&again);
    CHECK(!memcmp(&again, &g, sizeof g));
    /* its opacity does not change its colour */
    g.point[6].color = (g.point[6].color & 0xFFFFFF) | 0x10000000;
    fx_tidy(&g);
    CHECK((g.point[6].color ^ again.point[6].color) == 0x89000000);
    /* in rings, between the two beside it */
    Fx r = halo_preset(3);
    r.points = 3;
    r.point[0] = (HaloPoint){ 0, 0, 0x00FF0000, 0 };
    r.point[1] = (HaloPoint){ .5f, 0, 0xFF000000, 1 };
    r.point[2] = (HaloPoint){ 1, 0, 0x000000FF, 0 };
    fx_tidy(&r);
    CHECK(r.point[1].color == 0xFF800080);
}

/* A colour over the layer: only where it has something, and each place in its own. */
static void filled(void)
{
    Effects *e = effects_new(NULL);
    Store *s = square(300, 300, 500, 400, 0xFF808080), *o;
    e->n = 1;
    Fx *f = &e->v[0];
    *f = fx_usual(FX_FILL);
    f->point[0].color = 0xFFFF0000;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK(pixel(o, 300, 300) == 0xFFFF0000 && pixel(o, 499, 399) == 0xFFFF0000 && pixel(o, 299, 350) == 0 && pixel(o, 500, 350) == 0);
    store_free(o);
    f->v[FILL_OPACITY] = 50;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK(most_apart(pixel(o, 400, 350), 0xFFC04040) <= 1);
    store_free(o);
    f->v[FILL_OPACITY] = 100;
    f->v[FILL_BLEND] = BLEND_MULTIPLY;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK(most_apart(pixel(o, 400, 350), 0xFF800000) <= 1);
    store_free(o);
    /* from the left to the right: of the layer, and of the canvas */
    *f = fx_usual(FX_FILL);
    f->v[FILL_SHAPE] = FILL_LINEAR;
    f->v[FILL_ANGLE] = 0;
    CHECK(fx_by_shape(e));
    o = fx_render(s, e, 4, 4, NULL);
    CHECK((pixel(o, 300, 350) & 255) <= 1 && (pixel(o, 499, 350) & 255) >= 254 && most_apart(pixel(o, 400, 350), 0xFF808080) <= 1 && pixel(o, 400, 300) == pixel(o, 400, 399));
    store_free(o);
    f->v[FILL_FRAME] = FILL_CANVAS;
    CHECK(!fx_by_shape(e));
    o = fx_render(s, e, 4, 4, (const double[4]){ 0, 0, 1000, 1000 });
    CHECK(abs((int)(pixel(o, 300, 350) & 255) - 77) <= 1 && abs((int)(pixel(o, 499, 350) & 255) - 127) <= 1);
    store_free(o);
    /* down, as text is read, and in circles from the middle */
    f->v[FILL_FRAME] = FILL_CONTENT;
    f->v[FILL_ANGLE] = 90;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK((pixel(o, 400, 300) & 255) <= 2 && (pixel(o, 400, 399) & 255) >= 253 && pixel(o, 300, 350) == pixel(o, 499, 350));
    store_free(o);
    f->v[FILL_SHAPE] = FILL_RADIAL;
    o = fx_render(s, e, 4, 4, NULL);
    CHECK((pixel(o, 400, 350) & 255) <= 3 && (pixel(o, 300, 350) & 255) >= 253 && most_apart(pixel(o, 350, 350), 0xFF808080) <= 2 && (pixel(o, 301, 301) & 255) == 255);
    store_free(o);
    /* stops in any order, at the same place and out of it */
    Fx g = fx_usual(FX_FILL);
    g.points = 4;
    g.point[0] = (HaloPoint){ 2, 5, 0xFF0000FF, 1 };
    g.point[1] = (HaloPoint){ .5f, 0, 0xFFFF0000, 0 };
    g.point[2] = (HaloPoint){ .5f, 0, 0xFF00FF00, 0 };
    g.point[3] = (HaloPoint){ -1, 0, 0xFFFFFFFF, 0 };
    fx_tidy(&g);
    CHECK(g.point[0].x == 0 && g.point[3].x == 1 && !g.point[3].mix && !g.point[3].y && g.point[1].color == 0xFFFF0000 && g.point[2].color == 0xFF00FF00);
    g.v[FILL_SHAPE] = FILL_CONIC;
    f->v[FILL_SHAPE] = FILL_LINEAR;
    e->v[1] = g;
    e->v[2] = halo_preset(5);
    e->v[2].point[0].mix = 1;
    e->n = 3;
    fx_tidy(&e->v[2]);
    /* and what is written comes back the same */
    JsonOut w = { 0 };
    jw_begin(&w, NULL, '{');
    effects_write(&w, e);
    jw_end(&w, '}');
    JsonDoc d;
    CHECK(json_parse(&d, w.sb.s, w.sb.n));
    Effects *back = effects_read(json_get(d.root, "effects"));
    CHECK(back && back->n == 3);
    for (int i = 0; back && i < 3; i++) CHECK(!memcmp(&back->v[i], &e->v[i], offsetof(Fx, id)));      /* its number is another one */
    if (back) effects_free(back);
    json_free(&d);
    sb_free(&w.sb);
    store_free(s);
    effects_free(e);
}

/* What a project of before says is still seen, nearly the same. */
static void old_ones(void)
{
    static const char text[] = "[{\"kind\":\"shadow\",\"distance\":40,\"angle\":0,\"blur\":0,\"opacity\":100},{\"kind\":\"outline\",\"width\":10,\"color\":\"#FF0000\"},"
        "{\"kind\":\"glow\",\"size\":40,\"fade\":100,\"along\":1,\"color\":\"#0000FF\",\"color2\":\"#FF0000\"},{\"kind\":\"later\"},{\"kind\":\"glow\",\"off\":true}]";
    JsonDoc d;
    CHECK(json_parse(&d, text, sizeof text - 1));
    Effects *e = effects_read(d.root), *one_ = effects_new(NULL);
    CHECK(e && e->n == 4 && e->v[3].off && e->v[3].v[HALO_SYMMETRY] == EVEN_ALL);
    Store *s = square(300, 300, 500, 400, 0xFF808080);
    one_->n = 1;
    one_->v[0] = e->v[0];
    Store *o = fx_render(s, one_, 4, 4, NULL);
    CHECK(pixel(o, 539, 350) == 0xFF000000 && pixel(o, 540, 350) == 0 && pixel(o, 299, 350) == 0);
    store_free(o);
    one_->v[0] = e->v[1];
    o = fx_render(s, one_, 4, 4, NULL);
    CHECK(pixel(o, 291, 350) == 0xFFFF0000 && pixel(o, 288, 350) == 0);
    store_free(o);
    one_->v[0] = e->v[2];
    o = fx_render(s, one_, 4, 4, NULL);
    u32 l = pixel(o, 292, 350), m = pixel(o, 400, 292), r = pixel(o, 507, 350), up = pixel(o, 330, 292);
    CHECK(l >> 24 < 32 && r >> 24 > 100 && m >> 24 > up >> 24 && m >> 24 < r >> 24);
    CHECK((r >> 16 & 255) > 8 * (r & 255) && abs((int)(m >> 16 & 255) - (int)(m & 255)) < 20);
    store_free(o);
    /* and written as it is now, it comes back the same */
    JsonOut w = { 0 };
    JsonDoc back;
    jw_begin(&w, NULL, '{');
    effects_write(&w, e);
    jw_end(&w, '}');
    CHECK(json_parse(&back, w.sb.s, w.sb.n));
    Effects *b = effects_read(json_get(back.root, "effects"));
    CHECK(effects_same(e, b));
    effects_free(b);
    effects_free(e);
    effects_free(one_);
    json_free(&back);
    json_free(&d);
    sb_free(&w.sb);
    store_free(s);
}

static Effects *some(int which)
{
    Effects *e = effects_new(NULL);
    e->v[e->n++] = fx_usual(FX_BLUR);
    e->v[0].v[BLUR_RADIUS] = 3;
    if (which) {
        e->v[e->n++] = halo_preset(which > 1 ? 5 : 1);
        if (which > 1) e->v[1].v[HALO_ISLANDS] = 1;
        e->v[e->n++] = halo_preset(0);
    }
    return e;
}

static void put_effects(u32 layer, Effects *e) { edit_do((Edit){ .kind = EDIT_LAYER_EFFECTS, .layer = layer, .fx = e }); }

static void stroke(float x0, float y0, float x1, float y1, u32 color)
{
    Brush b = { .size = 30, .hardness = .5f, .opacity = 1, .flow = 1, .spacing = .1f, .color = color };
    paint_begin(&b);
    paint_to(x0, y0);
    for (int i = 1; i <= 8; i++) paint_to(x0 + (x1 - x0) * (float)i / 8, y0 + (y1 - y0) * (float)i / 8);
    paint_end();
}

static void open_new(int w, int h)
{
    Project *p = project_new("p", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    project_add(p, canvas_make("c", w, h, 0xFFFFFFFF, "a"), 0);
    paint_open(p);
    now();
}

static void painted(void)
{
    open_new(900, 700);
    for (int k = 0; k < 3; k++) {
        put_effects(0, some(k));
        CHECK(fresh(now(), nth(0)));
        for (int i = 0; i < 4; i++) {
            stroke(100 + 150.f * (float)i, 100, 700, 200 + 100.f * (float)i, 0xFF2060C0);
            CHECK(fresh(now(), nth(0)));
        }
        paint_undo();
        CHECK(fresh(now(), nth(0)));
        paint_undo();
        paint_redo();
        CHECK(fresh(now(), nth(0)));
        edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .a = 37, .b = -21, .gesture = 5 + (u32)k });
        edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .a = 137, .b = -91, .gesture = 5 + (u32)k });
        CHECK(fresh(now(), nth(0)));
        edit_do((Edit){ .kind = EDIT_LAYER_TURN, .a = 0 });
        CHECK(fresh(now(), nth(0)));
        paint_undo();
        CHECK(fresh(now(), nth(0)));
    }
    /* hidden, nothing is made; and seen again, it is right */
    edit_do((Edit){ .kind = EDIT_LAYER_HIDDEN, .a = 1 });
    put_effects(0, some(1));
    CHECK(!nth(0)->shown);
    edit_do((Edit){ .kind = EDIT_LAYER_HIDDEN, .a = 0 });
    CHECK(fresh(now(), nth(0)));
    /* light does not know what it will be over once it is joined, so here it is as paint */
    Effects *paint = some(1);
    paint->v[1].v[HALO_BLEND] = BLEND_NORMAL;
    put_effects(0, paint);
    /* a copy does not change with what is painted on the other */
    edit_do((Edit){ .kind = EDIT_LAYER_COPY });
    stroke(50, 600, 800, 600, 0xFFFF0000);
    CHECK(fresh(now(), nth(0)) && fresh(now(), nth(1)) && nth(0)->shown != nth(1)->shown);
    /* joined, they look the same */
    u32 before[2] = { 0 }, after[2] = { 0 };
    static const int at[2][2] = { { 400, 610 }, { 300, 180 } };
    for (int i = 0; i < 2; i++) compose_pick(now(), at[i][0], at[i][1], &before[i]);
    edit_do((Edit){ .kind = EDIT_LAYER_MERGE });
    for (int i = 0; i < 2; i++) compose_pick(now(), at[i][0], at[i][1], &after[i]);
    CHECK(now()->layer.n == 1 && !nth(0)->fx && !nth(0)->shown);
    for (int i = 0; i < 2; i++) for (int k = 0; k < 24; k += 8) CHECK(abs((int)(before[i] >> k & 255) - (int)(after[i] >> k & 255)) <= 2);
    put_effects(0, some(1));
    compose_pick(now(), 400, 610, &before[0]);
    edit_do((Edit){ .kind = EDIT_LAYER_BAKE });
    compose_pick(now(), 400, 610, &after[0]);
    CHECK(!nth(0)->fx && before[0] == after[0]);
    paint_undo();
    CHECK(nth(0)->fx && fresh(now(), nth(0)));
}

static void text(u32 id, const char *s, int x, int y, double size)
{
    Origin o = { .kind = ORIGIN_TEXT, .m = { 1, 0, x, 0, 1, y }, .size = size, .color = 0xFF000000, .family = "Arial", .style = "Regular" };
    Edit e = { .kind = EDIT_LAYER_ORIGIN, .layer = id, .origin = origin_new(&o, s) };
    str_copy(e.path, sizeof e.path, "C:\\Windows\\Fonts\\arial.ttf");
    edit_do(e);
}

static const Layer *by_id(u32 id) { const Canvas *c = now(); int i = canvas_find_layer(c, id); return i < 0 ? NULL : &c->layer.v[i]; }

static void written(void)
{
    open_new(900, 700);
    u32 a = doc_new_id(), b = doc_new_id();
    int box[4], was[4];
    text(a, "Hola", 100, 200, 90);
    CHECK(by_id(a) && by_id(a)->origin);
    if (!store_bounds(by_id(a)->store, was)) { printf("fx       no Arial here: texts are not looked at\n"); return; }
    /* blurred, and still a text */
    put_effects(a, some(2));
    CHECK(by_id(a)->origin && fresh(now(), by_id(a)));
    text(a, "Hola a todos", 100, 200, 90);
    CHECK(by_id(a)->fx && by_id(a)->shown && fresh(now(), by_id(a)) && store_bounds(by_id(a)->store, box) && box[2] > was[2] + 100);

    /* its letters are its pieces, each one with its dot or its accent */
    text(a, "\xC3\xA1ij \xC3\xB1", 100, 200, 90);
    CHECK(store_bounds(by_id(a)->store, box));
    Islands *is = islands_new(by_id(a)->store, box);
    bool used[64] = { 0 };
    int letters = 0;
    for (size_t i = 0; i < (size_t)is->w * (size_t)is->h; i++) if (is->label[i] && is->label[i] < 64 && !used[is->label[i]]) { used[is->label[i]] = true; letters++; }
    CHECK(letters == 4);
    islands_free(is);
    text(a, "Hola a todos", 100, 200, 90);

    /* one says what the other says, but goes its own way */
    text(b, "Otro", 100, 500, 40);
    edit_do((Edit){ .kind = EDIT_LAYER_TWIN, .layer = b, .a = (int)a });
    CHECK(by_id(b)->twins && by_id(a)->twins == by_id(b)->twins && !strcmp(by_id(b)->origin->text, "Hola a todos") && by_id(b)->origin->size == 40);
    text(b, "Adi\xC3\xB3s", 100, 500, 40);
    CHECK(!strcmp(by_id(a)->origin->text, "Adi\xC3\xB3s") && by_id(a)->origin->size == 90 && !strcmp(by_id(a)->name, "Adi\xC3\xB3s") && fresh(now(), by_id(a)));
    paint_undo();
    CHECK(!strcmp(by_id(a)->origin->text, "Hola a todos") && !strcmp(by_id(b)->origin->text, "Hola a todos"));
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = a, .a = 10, .b = 0 });
    CHECK(by_id(a)->origin->m[2] == 110 && by_id(b)->origin->m[2] == 100);

    /* one goes with the other, and not by itself */
    edit_do((Edit){ .kind = EDIT_LAYER_FOLLOW, .layer = b, .a = (int)a });
    CHECK(by_id(b)->follow == a);
    why_not = NULL;
    edit_do((Edit){ .kind = EDIT_LAYER_FOLLOW, .layer = a, .a = (int)b });
    CHECK(!by_id(a)->follow && why_not && !strcmp(why_not, "layer.follow.circle"));
    why_not = NULL;
    edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = b, .a = 5, .b = 5 });
    CHECK(by_id(b)->origin->m[2] == 100 && why_not && !strcmp(why_not, "layer.follows"));
    for (int i = 1; i <= 5; i++) edit_do((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = a, .a = i * 8, .b = i * 4, .gesture = 77 });
    CHECK(by_id(a)->origin->m[2] == 150 && by_id(b)->origin->m[2] == 140 && by_id(b)->origin->m[5] == 520 && fresh(now(), by_id(a)));
    edit_do((Edit){ .kind = EDIT_LAYER_SCALE, .layer = a, .m = { 90, 1, 1 }, .b = 1 });
    CHECK(fabs(by_id(b)->origin->m[0]) < 1e-9 && fabs(by_id(b)->origin->m[3] - 1) < 1e-9 && fabs(by_id(a)->origin->m[3] - 1) < 1e-9);
    paint_undo();
    CHECK(by_id(b)->origin->m[2] == 140 && by_id(b)->origin->m[0] == 1);

    /* and all of it comes back from the disk */
    char path[MAX_PATH + 40];
    const char *why;
    GetTempPathA(MAX_PATH, path);
    snprintf(path + strlen(path), 40, "iro_fx_%lu.iro", GetCurrentProcessId());
    int missing;
    CHECK(project_save(project_current(), path, &missing));
    Project *p = project_load(path, &why);
    CHECK(p != NULL);
    if (p) {
        const Canvas *c = p->canvas.v[0], *old = now();
        const Layer *l = &c->layer.v[1], *m = &c->layer.v[2];
        CHECK(c->layer.n == 3 && effects_same(l->fx, old->layer.v[1].fx) && l->twins && l->twins == m->twins && !l->follow && m->follow == l->id && !m->fx);
        CHECK(l->shown && apart(l->shown, old->layer.v[1].shown, c->w, c->h) <= 1);
        project_free(p);
    }
    fs_remove(path);
    /* without it, the other is free */
    edit_do((Edit){ .kind = EDIT_LAYER_DELETE, .layer = a });
    CHECK(!by_id(b)->follow);
}

static void white(void)
{
    open_new(600, 600);
    stroke(100, 100, 500, 100, 0xFFE8D2B0);
    edit_do((Edit){ .kind = EDIT_LAYER_WHITE, .a = 300, .b = 100, .c = 2 });
    u32 v = 0;
    for (int way = 0; way < 2; way++) {
        CHECK(nth(0)->fx && nth(0)->fx->n == 1 && nth(0)->fx->v[0].kind == FX_COLOR && nth(0)->fx->v[0].v[COLOR_WARMTH] < -5);
        v = pixel(layer_seen(nth(0)), 300, 100);
        CHECK(abs((int)(v >> 16 & 255) - (int)(v & 255)) <= 2 && abs((int)(v >> 16 & 255) - (int)(v >> 8 & 255)) <= 2);
        put_effects(0, NULL);
        edit_do((Edit){ .kind = EDIT_LAYER_WHITE });
    }
}

static void speed(void)
{
    Store *s = store_new(0, 0, 16, 12);
    for (int i = 0; i < 16 * 12; i++) { s->at[i] = block_new(); for (int k = 0; k < TILE * TILE; k++) s->at[i]->px[k] = 0xFF000000u | (u32)(k * 77 + i); }
    static const char *const names[] = { "blur 20", "shadow", "aurora", "pieces", "colour" };
    static const FxKind kind[] = { FX_BLUR, FX_HALO, FX_HALO, FX_HALO, FX_COLOR };
    printf("fx       12.6 Mpx:");
    for (int i = 0; i < COUNT(kind); i++) {
        Effects *e = effects_new(NULL);
        e->n = 1;
        e->v[0] = fx_usual(kind[i]);
        if (!i) e->v[0].v[0] = 20;
        if (i == 2 || i == 3) e->v[0] = halo_preset(5);
        if (i == 3) e->v[0].v[HALO_ISLANDS] = 1;
        if (kind[i] == FX_COLOR) e->v[0].v[COLOR_WARMTH] = 20;
        double t = clock_now();
        store_free(fx_render(s, e, 16, 12, NULL));
        printf(" %s %.0f ms%s", names[i], (clock_now() - t) * 1000, i + 1 < COUNT(kind) ? "," : "\n");
        effects_free(e);
    }
    store_free(s);
}

int main(void)
{
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refused });
    blurs();
    plane();
    mixing();
    filled();
    old_ones();
    kinds();
    painted();
    written();
    white();
    speed();
    paint_stop();
    project_set_current(NULL);
    fonts_stop();
    jobs_stop();
    return REPORT("fx");
}
