/* Brushes with curves: as sharp at any size; pieces that add and take out; and curves from what is painted. */
#include "doc/pieces.h"
#include "doc/shade.h"
#include "doc/stamp.h"
#include "gfx/trace.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "test.h"

static void nothing(void) { }

static float star(float x, float y)         /* how far inside, from -1 to 1 */
{
    float a = atan2f(x, -y), r = hypotf(x, y), part = 2 * IRO_PI / 5;
    a = fabsf(a - part * floorf(a / part + .5f));
    float cx = .42f * cosf(part / 2), cy = .42f * sinf(part / 2), px = r * cosf(a), py = r * sinf(a);
    return -((px - 1) * cy - py * (cx - 1)) / hypotf(cy, cx - 1);
}

static void ready(void)
{
    for (int s = 0; s < NIB_SHAPES; s++) {
        static float seg[8000][4];
        Nib *n = nib_ready(s);
        int k = nib_outline(n, seg, COUNT(seg));
        bool in = k >= 3 && k < COUNT(seg);
        for (int i = 0; i < imin(k, COUNT(seg)); i++) in &= hypotf(seg[i][0], seg[i][1]) < 1.001f && hypotf(seg[i][2], seg[i][3]) < 1.001f;
        if (!in) printf("%s: %d pieces\n", nib_shape_id(s), k);
        CHECK(in && n->form && n->reach > 12);
        nib_free(n);
    }
    /* the star that was painted at 244 pixels, and one of 4000 */
    Nib *n = nib_ready(NIB_STAR);
    double cy = n->y0 + n->cy * n->cell, reach = nib_wide(n);
    CHECK(fabs(cy - (cosf(IRO_PI / 5) - 1) / 2) < 1e-3);        /* its middle is that of its box */
    for (int i = 0; i < 2; i++) {
        Stamp s = { 0 };
        float r = i ? 2000 : 122;
        double t = clock_now();
        stamp_make(&s, n, r);
        t = clock_now() - t;
        int off_ = 0;
        for (int y = -260; y <= 260; y++) for (int x = -260; x <= 260; x++) {
            float u = (float)x / 240, v = (float)y / 240, d = star((float)(u * reach), (float)(v * reach + cy)) / (float)reach * r, k = stamp_at(&s, u, v);
            if (fabsf(d) > 1.6f) off_ += d > 0 ? k < .99f : k > .01f;
        }
        printf("star     of %4.0f px: %d places wrong, ready in %.1f ms\n", r * 2, off_, t * 1000);
        CHECK(!off_);
        stamp_free(&s);
    }
    Nib *turned = nib_turn(n), *again = nib_curved(form_ref(n->form), n);
    CHECK(fabsf(turned->reach - n->reach) < 1e-3f && fabs(turned->x0 + turned->cx * turned->cell + cy) < 1e-6);
    CHECK(nib_same(n, again));          /* with the same curves nothing is lost, however many times */
    nib_free(turned);
    nib_free(again);
    nib_free(n);
    /* what each place paints is still there */
    n = nib_ready(2);
    Nib *hard = nib_ready(0);
    Stamp a = { 0 }, b = { 0 };
    stamp_make(&a, n, 300);
    stamp_make(&b, hard, 300);
    CHECK(stamp_at(&a, 0, 0) > .95f && stamp_at(&a, .5f, 0) < .8f && stamp_at(&a, .98f, 0) < .1f && stamp_at(&b, .98f, 0) == 1 && stamp_at(&b, 1.01f, 0) == 0);
    stamp_free(&a);
    stamp_free(&b);
    nib_free(n);
    nib_free(hard);
}

static float bitten(float x, float y)       /* a disc with a bar taken out of it, that goes on past its edge */
{
    float disc = 1 - hypotf(x, y), bar = fmin2(.3f - fabsf(y), x);
    return fmin2(disc, -bar);
}

static void pieces(void)
{
    Form *f = form_new(NULL), *bar = form_read("M0 -.3H3V.3H0Z");
    form_add_circle(f, 0, 0, 1);
    Path p = { .keep = true };
    path_reset(&p, .01f);
    form_outline(bar, &p);
    form_take(f, &p, 1, 1, 0, 0);
    path_free(&p);
    form_free(bar);
    CHECK(f->loops == 2 && piece_adds(f, 0) && piece_adds(f, 1));
    piece_set(f, 1, false);
    CHECK(!piece_adds(f, 1));
    double box[4], reach;
    CHECK(pieces_box(f, box, &reach) && fabs(box[2] - .954) < .01 && fabs(box[0] + 1) < .002);         /* what the bar has out of the disc is nothing */
    Nib *n = nib_curved(form_ref(f), NULL);
    Stamp s = { 0 };
    stamp_make(&s, n, 400);
    float cx = (float)(n->x0 + n->cx * n->cell), cy = (float)(n->y0 + n->cy * n->cell), k = (float)nib_wide(n);
    int off_ = 0;
    for (int y = -450; y < 450; y += 2) for (int x = -450; x < 450; x += 2) {
        float u = (float)x / 400, v = (float)y / 400, d = bitten(u * k + cx, v * k + cy) / k * 400, is = stamp_at(&s, u, v);
        if (fabsf(d) > 2) off_ += d > 0 ? is < .99f : is > .01f;
    }
    CHECK(!off_);
    stamp_free(&s);
    nib_free(n);
    piece_set(f, 1, true);
    CHECK(pieces_box(f, box, &reach) && fabs(box[2] - 3) < .01);
    piece_drop(f, 1);
    CHECK(f->loops == 1 && f->nodes == 4);
    form_free(f);
    /* those of somebody else: the hole is what goes the other way, wherever it is written */
    f = form_read("M.2 .2V.8H.8V.2ZM0 0H1V1H0ZM.4 .4H.6V.6H.4Z");
    pieces_arrange(f);
    CHECK(f->loops == 3 && piece_adds(f, 0) && !piece_adds(f, 1) && piece_adds(f, 2) && f->node[0].p[NODE_AT][0] == 0);
    form_free(f);
}

static void traced(void)
{
    enum { W = 400 };
    float *v = mem_alloc(W * W * sizeof *v);
    for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) {
        float in = 0;                   /* as anything painted: with soft edges of a pixel */
        for (int k = 0; k < 16; k++) in += star(((float)x + ((float)(k % 4) + .5f) / 4 - 200) / 180, ((float)y + ((float)(k / 4) + .5f) / 4 - 200) / 180) > 0;
        v[y * W + x] = in / 16;
    }
    Path p = { .keep = true };
    path_reset(&p, .05f);
    double t = clock_now();
    trace_edges(v, W, W, .5f, .45f, &p);
    t = clock_now() - t;
    Form *f = form_new(NULL);
    form_take(f, &p, 1 / 180., 1 / 180., -200 / 180., -200 / 180.);
    double far_ = 0;
    for (int i = 0; i < 10; i++) {
        double least = 9, a = i * IRO_PI / 5, r = i & 1 ? .42 : 1;
        for (int k = 0; k < f->nodes; k++) least = fmin(least, hypot(f->node[k].p[NODE_AT][0] - sin(a) * r, f->node[k].p[NODE_AT][1] + cos(a) * r));
        far_ = fmax(far_, least * 180);
    }
    printf("trace    a star: %d nodes, its corners %.2f px off, %.1f ms\n", f->nodes, far_, t * 1000);
    CHECK(f->loops == 1 && f->nodes == 10 && far_ < 1.2);
    form_free(f);
    /* a ring: two smooth curves of few nodes */
    for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) v[y * W + x] = fclamp(30 - fabsf(hypotf((float)x + .5f - 200, (float)y + .5f - 200) - 150) + .5f, 0, 1);
    path_reset(&p, .05f);
    trace_edges(v, W, W, .5f, .45f, &p);
    f = form_new(NULL);
    form_take(f, &p, .005, .005, -1, -1);
    CHECK(f->loops == 2 && f->nodes <= 24);
    double off = 0;
    for (int i = 0; i < p.pt.n; i++) { double r = hypot(p.pt.v[i].x - 200, p.pt.v[i].y - 200); off = fmax(off, fmin(fabs(r - 180), fabs(r - 120))); }
    int smooth = 0;
    for (int i = 0; i < f->nodes; i++) smooth += form_smooth(f, i);
    printf("trace    a ring: %d nodes, %d of them smooth, %.2f px off\n", f->nodes, smooth, off);
    CHECK(off < .7 && smooth == f->nodes);
    pieces_arrange(f);
    CHECK(piece_adds(f, 0) && !piece_adds(f, 1));
    form_free(f);
    path_free(&p);
    mem_free(v);
}

static void from_matrix(void)
{
    /* one that was made at once is that very one; another is as it was */
    Nib *m = nib_shape(NIB_STAR, 32, 32), *n = nib_traced(m), *r = nib_ready(NIB_STAR);
    CHECK(nib_same(n, r));
    nib_free(m); nib_free(n); nib_free(r);
    m = nib_new(12, 6);
    for (int i = 0; i < 6; i++) for (int k = 0; k < 4; k++) { m->at[i * 12 + k] = 255; m->at[i * 12 + 8 + k] = 100; }
    nib_settle(m);
    n = nib_traced(m);
    CHECK(n->form && n->form->loops == 2 && fabs(nib_wide(n) - 1) < .05);         /* its corners are not round any more */
    Stamp a = { 0 }, b = { 0 };
    stamp_make(&a, m, 200);
    stamp_make(&b, n, 200);
    double apart = 0, all = 0;
    for (int y = -200; y < 200; y += 2) for (int x = -200; x < 200; x += 2) { float p = stamp_at(&a, (float)x / 200, (float)y / 200), q = stamp_at(&b, (float)x / 200, (float)y / 200); apart += fabsf(p - q); all += p; }
    printf("traced   a matrix of two pieces: %.1f %% apart\n", apart / all * 100);
    CHECK(apart < all * .03);
    stamp_free(&a);
    stamp_free(&b);
    nib_free(m);
    nib_free(n);
}

int main(void)
{
    jobs_start(nothing);
    ready();
    pieces();
    traced();
    from_matrix();
    jobs_stop();
    return REPORT("curved");
}
