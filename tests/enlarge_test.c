/* What is seen from close: text has to be as if the canvas were that big, and pixels as they are. */
#include "color/print.h"
#include "doc/compose.h"
#include "doc/dress.h"
#include "doc/enlarge.h"
#include "doc/fill.h"
#include "doc/live.h"
#include "doc/transform.h"
#include "fx/fx.h"
#include "jobs/jobs.h"
#include "media/media.h"
#include "platform/clock.h"
#include "test.h"

#define W 900
#define H 600
static void nothing(void) { }

static Origin *text(const char *s, double size, double x, double y, u32 color)
{
    Origin o = { .kind = ORIGIN_TEXT, .m = { 1, 0, x, 0, 1, y }, .size = size, .color = color };
    strcpy(o.family, "Segoe UI");
    strcpy(o.style, "Regular");
    return origin_new(&o, s);
}

static void add(const Project *p, Canvas *c, Origin *o, const Fx *fx)
{
    Layer l = { .id = doc_new_id(), .opacity = 100, .origin = o, .store = media_draw(p, o, c->tw, c->th) };
    if (fx) { l.fx = effects_new(NULL); l.fx->v[l.fx->n++] = *fx; }
    vec_push(&c->layer, l);
}

/* The same project k times as big; with its painted layer in blocks. */
static Project *scene(int k, u32 paper, const Fx *fx, Blend blend)
{
    Project *p = project_new("p", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    Canvas *c = canvas_make("c", W * k, H * k, paper, "l");
    Store *s = c->layer.v[0].store;
    for (int i = 0; i < s->w * s->h; i++) {
        Block *b = s->at[i] = block_new();
        int ox = i % s->w * TILE, oy = i / s->w * TILE;
        for (int q = 0; q < TILE * TILE; q++) {
            int x = (ox + q % TILE) / k, y = (oy + q / TILE) / k;
            b->px[q] = x < W && y < H && x / 30 % 2 ? 0xFF000000u | (u32)(x * 2654435761u + (u32)y * 40503u) >> 8 : 0;
        }
    }
    add(p, c, text("Agua\ny sal", 90 * k, 200 * k, 200 * k, 0xFFC03020), fx);
    c->layer.v[1].blend = blend;
    c->layer.v[1].opacity = 80;
    project_add(p, c, 0);
    canvas_dress(c);
    return p;
}

/* How far apart that part is from the same of the project that is really that big. */
static double apart(int k, int bx, int by, const Fx *fx, Blend blend, int *worst)
{
    enum { T = 3 };
    Project *p = scene(1, 0xFFFFFFFF, fx, blend), *big = scene(k, 0xFFFFFFFF, fx ? &(Fx){ 0 } : NULL, blend);
    Canvas *b = big->canvas.v[0];
    if (fx) {                           /* the same effects, as many times as big */
        Fx f = *fx;
        if (f.kind == FX_BLUR) f.v[0] *= (float)k; else if (f.kind == FX_HALO) for (int i = HALO_RIGHT; i <= HALO_Y; i++) f.v[i] *= (float)k;
        store_free(b->layer.v[1].shown);
        b->layer.v[1].shown = NULL;
        b->layer.v[1].fx->v[0] = f;
        canvas_dress(b);
    }
    const int box[4] = { bx * TILE, by * TILE, (bx + T) * TILE, (by + T) * TILE }, whole[4] = { 0, 0, TILE, TILE };
    Enlarged *e = enlarge_new(p, p->canvas.v[0], k, k, box);
    static u32 a[TILE * TILE], o[TILE * TILE];
    double sum = 0;
    *worst = 0;
    for (int t = 0; t < T * T; t++) {
        enlarge_tile(e, t % T, t / T, a);
        compose_box(b, bx + t % T, by + t / T, whole, o, true, CM_RGB, PRINT_COATED);
        for (int i = 0; i < TILE * TILE; i++) for (int sh = 0; sh < 32; sh += 8) {
            int d = abs((int)(a[i] >> sh & 255) - (int)(o[i] >> sh & 255));
            sum += d;
            *worst = imax(*worst, d);
        }
    }
    enlarge_free(e);
    project_free(p);
    project_free(big);
    return sum / (T * T * TILE * TILE * 4);
}

int main(void)
{
    jobs_start(nothing);
    int worst;
    /* text alone: the same letters, to the last pixel */
    double d = apart(4, 3, 2, NULL, BLEND_NORMAL, &worst);
    printf("enlarge  text: %.4f apart, %d at most\n", d, worst);
    CHECK(worst <= 1);
    d = apart(4, 3, 2, NULL, BLEND_MULTIPLY, &worst);
    CHECK(worst <= 1);
    /* with effects, in the part that is seen, as if all of it were there */
    Fx blur = fx_usual(FX_BLUR), halo = fx_usual(FX_HALO), aside;
    aside = halo;
    aside.v[HALO_SYMMETRY] = EVEN_NONE;
    aside.v[HALO_RIGHT] = 40; aside.v[HALO_X] = 6; aside.v[HALO_BLEND] = BLEND_SCREEN;
    Fx own = fx_usual(FX_FILL), page = own;
    own.v[FILL_SHAPE] = FILL_LINEAR; own.v[FILL_ANGLE] = 30;
    page.v[FILL_SHAPE] = FILL_RADIAL; page.v[FILL_FRAME] = FILL_CANVAS; page.v[FILL_X] = 10;
    const struct { const char *name; Fx f; } with[] = { { "blur", blur }, { "halo", halo }, { "aside", aside }, { "fill", own }, { "page", page } };
    for (int i = 0; i < COUNT(with); i++) {
        d = apart(4, 3, 2, &with[i].f, BLEND_NORMAL, &worst);
        printf("enlarge  %s: %.4f apart, %d at most\n", with[i].name, d, worst);
        CHECK(d < .5);
    }
    aside.v[HALO_ISLANDS] = 1;
    d = apart(4, 3, 2, &aside, BLEND_NORMAL, &worst);
    printf("enlarge  pieces: %.4f apart, %d at most\n", d, worst);
    CHECK(d < .5);

    /* pixels stay pixels, at sizes that are not whole and with others for each side */
    Project *p = scene(1, 0, NULL, BLEND_NORMAL);
    Canvas *c = p->canvas.v[0];
    CHECK(enlarge_any(c));
    Store *plain = store_ref(c->layer.v[0].store);
    c->layer.v[1].hidden = true;
    CHECK(!enlarge_any(c));
    const double zx = 3.7, zy = 2.9;
    const int box[4] = { 2 * TILE, TILE, 4 * TILE, 3 * TILE };
    static u32 out[TILE * TILE];
    Enlarged *e = enlarge_new(p, c, zx, zy, box);
    int wrong = 0;
    for (int t = 0; t < 4; t++) {
        enlarge_tile(e, t % 2, t / 2, out);
        wrong += enlarge_has(e, t % 2, t / 2);
        for (int i = 0; i < TILE * TILE; i++) {
            int x = (int)floor(((2 + t % 2) * TILE + i % TILE + .5) / zx), y = (int)floor(((1 + t / 2) * TILE + i / TILE + .5) / zy);
            wrong += out[i] != store_get(plain, x / TILE, y / TILE)->px[y % TILE * TILE + x % TILE];
        }
    }
    CHECK(!wrong);
    enlarge_free(e);
    store_free(plain);
    c->layer.v[1].hidden = false;

    /* a layer that shows the text turned is drawn from the text too; the mask holds */
    Layer live = { .id = doc_new_id(), .opacity = 100, .store = store_new(0, 0, c->tw, c->th), .live = { .of = c->layer.v[1].id, .angle = 30, .size = 1, .px = 300, .py = 250, .x = 200 } };
    vec_push(&c->layer, live);
    live_place(c, 1);
    canvas_dress(c);
    c->layer.v[0].hidden = c->layer.v[1].hidden = true;
    CHECK(enlarge_any(c));
    const int all[4] = { 0, 0, 12 * TILE, 8 * TILE };
    e = enlarge_new(p, c, 3, 3, all);
    double ink = 0, was = 0;
    int soft = 0, hard = 0;
    for (int t = 0; t < 12 * 8; t++) {
        enlarge_tile(e, t % 12, t / 12, out);
        for (int i = 0; i < TILE * TILE; i++) { u32 a = out[i] >> 24; ink += a; soft += a > 0 && a < 255; hard += a == 255; }
    }
    const Store *small_ = c->layer.v[2].store;
    for (int i = 0; i < small_->w * small_->h; i++) for (int q = 0; small_->at[i] && q < TILE * TILE; q++) was += small_->at[i]->px[q] >> 24;
    printf("enlarge  shown turned: %.0f of ink for %.0f; %.1f %% of it at an edge\n", ink / 9 / 255, was / 255, 100. * soft / (soft + hard));
    CHECK(fabs(ink / 9 / was - 1) < .01 && soft < hard / 4);
    enlarge_free(e);
    project_free(p);

    /* how long a window takes, and from as close as one can get */
    for (int i = 0; i < 4; i++) {
        p = scene(1, 0xFFFFFFFF, i ? &with[i - 1].f : NULL, BLEND_NORMAL);
        for (int z = 4; z <= 64; z *= 4) {
            int x = 215 * z / TILE, y = 150 * z / TILE;
            const int view[4] = { x * TILE, y * TILE, (x + 10) * TILE, (y + 6) * TILE };
            double t0 = clock_now();
            e = enlarge_new(p, p->canvas.v[0], z, z, view);
            double t1 = clock_now();
            for (int t = 0; t < 60; t++) enlarge_tile(e, t % 10, t / 10, out);
            printf("enlarge  2560 x 1536 at %d00 %%, %s: %.0f ms, and %.0f to put it together in one thread\n", z, i ? with[i - 1].name : "text", (t1 - t0) * 1000, (clock_now() - t1) * 1000);
            enlarge_free(e);
        }
        project_free(p);
    }
    jobs_stop();
    return REPORT("enlarge");
}
