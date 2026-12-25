/* The half of JPEG XL with loss: blocks of cosines of 27 shapes, from 8 x 8 to 256 x 256. */
#include "files/jxl/frame.h"
#include "files/jxl/tables.h"
#include "jobs/jobs.h"

#define SHAPES 27
#define TABLES 17
#define ORDERS 13
#define NONE 255

static const u8 shape_w[SHAPES] = { 1, 1, 1, 1, 2, 4, 1, 2, 1, 4, 2, 4, 1, 1, 1, 1, 1, 1, 8, 4, 8, 16, 8, 16, 32, 16, 32 };     /* in blocks of 8 */
static const u8 shape_h[SHAPES] = { 1, 1, 1, 1, 2, 4, 2, 1, 4, 1, 4, 2, 1, 1, 1, 1, 1, 1, 8, 8, 4, 16, 16, 8, 32, 32, 16 };
static const u8 shape_order[SHAPES] = { 0, 1, 1, 1, 2, 3, 4, 4, 5, 5, 6, 6, 1, 1, 1, 1, 1, 1, 7, 8, 8, 9, 10, 10, 11, 12, 12 };
static const u8 shape_table[SHAPES] = { 0, 1, 2, 3, 4, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 10, 10, 11, 12, 12, 13, 14, 14, 15, 16, 16 };
static const u8 order_shape[ORDERS] = { 0, 1, 4, 5, 6, 8, 10, 18, 19, 21, 22, 24, 25 };
static const u8 table_shape[TABLES] = { 0, 1, 2, 3, 4, 5, 7, 9, 11, 12, 14, 18, 20, 21, 23, 24, 26 };

typedef struct { int bands; float v[3][17]; } Curve;

struct VarDct {
    int bw, bh;                         /* blocks, up to where the halved ones are whole */
    int scale, lf_quant, extra_lf;
    /* contexts */
    int cuts[3], cut[3][15], lf_kinds, qcuts, qcut[15], kinds;
    u8 kind[39 * 64];
    /* colour out of the light */
    float per, base_x, base_b;
    int lf_x, lf_b;
    signed char *of_x, *of_b;           /* by squares of 64 */
    int tw;
    /* by blocks */
    Plane lf[3];
    u8 *lf_kind, *shape;                /* shape * 2 + 1 where it begins */
    u16 *quant;
    u8 *sharp;
    /* */
    float *table[TABLES];               /* what each number is worth, three one after another */
    int histograms;
    struct { Codes codes; u16 *order[ORDERS][3]; } pass[11];
    u16 *plain[ORDERS];
};

typedef struct { i32 *coef[3]; float *block[3], *t; } Group;

/* ---- what goes for all of it ---- */

bool vardct_open(Frame *f, Bits *b)
{
    static const u8 usual[39] = { 0, 1, 2, 2, 3, 3, 4, 5, 6, 6, 6, 6, 6, 7, 8, 9, 9, 10, 11, 12, 13, 14, 14, 14, 14, 14, 7, 8, 9, 9, 10, 11, 12, 13, 14, 14, 14, 14, 14 };
    VarDct *v = f->v = mem_alloc(sizeof *v);
    int most_h = imax(f->hs[0], imax(f->hs[1], f->hs[2])), most_v = imax(f->vs[0], imax(f->vs[1], f->vs[2]));
    v->bw = ((f->pw + (8 << most_h) - 1) >> (3 + most_h)) << most_h;
    v->bh = ((f->ph + (8 << most_v) - 1) >> (3 + most_v)) << most_v;
    v->tw = (v->bw + 7) / 8;
    size_t n = (size_t)v->bw * (size_t)v->bh;
    v->lf_kind = mem_alloc(n);
    v->shape = mem_alloc(n);
    memset(v->shape, NONE, n);
    v->quant = mem_alloc(n * 2);
    v->sharp = mem_alloc(n);
    v->of_x = mem_alloc((size_t)v->tw * (size_t)((v->bh + 7) / 8));
    v->of_b = mem_alloc((size_t)v->tw * (size_t)((v->bh + 7) / 8));

    v->scale = (int)bits_pick(b, 1, 11, 2049, 11, 4097, 12, 8193, 16);
    v->lf_quant = (int)bits_pick(b, 16, 0, 1, 5, 1, 8, 1, 16);
    v->lf_kinds = 1;
    v->kinds = 15;
    memcpy(v->kind, usual, sizeof usual);
    if (!bits_get(b, 1)) {
        for (int c = 0; c < 3; c++) {
            v->cuts[c] = (int)bits_get(b, 4);
            v->lf_kinds *= v->cuts[c] + 1;
            for (int i = 0; i < v->cuts[c]; i++) v->cut[c][i] = signed_of(bits_pick(b, 0, 4, 16, 8, 272, 16, 65808, 32));
        }
        v->qcuts = (int)bits_get(b, 4);
        for (int i = 0; i < v->qcuts; i++) v->qcut[i] = (int)bits_pick(b, 0, 2, 4, 3, 12, 5, 44, 8) + 1;
        int all = v->lf_kinds * (v->qcuts + 1);
        if (all > 64 || !groups_read(b, v->kind, 39 * all, &v->kinds) || v->kinds > 16) return false;
    }
    v->per = 84;
    v->base_b = 1;
    if (!bits_get(b, 1)) {
        v->per = (float)bits_pick(b, 84, 0, 256, 0, 2, 8, 258, 16);
        v->base_x = half_read(b);
        v->base_b = half_read(b);
        v->lf_x = (int)bits_get(b, 8) - 128;
        v->lf_b = (int)bits_get(b, 8) - 128;
    }
    for (int c = 0; c < 3; c++) if (!plane_new(&v->lf[c], v->bw >> f->hs[c], v->bh >> f->vs[c])) return false;
    return !b->over;
}

void vardct_free(Frame *f)
{
    VarDct *v = f->v;
    if (!v) return;
    mem_free(v->lf_kind); mem_free(v->shape); mem_free(v->quant); mem_free(v->sharp); mem_free(v->of_x); mem_free(v->of_b);
    for (int c = 0; c < 3; c++) plane_free(&v->lf[c]);
    for (int i = 0; i < TABLES; i++) mem_free(v->table[i]);
    for (int p = 0; p < 11; p++) { codes_free(&v->pass[p].codes); for (int i = 0; i < ORDERS; i++) for (int c = 0; c < 3; c++) if (v->pass[p].order[i][c] != v->plain[i]) mem_free(v->pass[p].order[i][c]); }
    for (int i = 0; i < ORDERS; i++) mem_free(v->plain[i]);
    mem_free(v);
    f->v = NULL;
}

/* ---- the means of the blocks ---- */

static void zone(const Frame *f, int g, int *x, int *y, int *w, int *h)     /* in blocks */
{
    *x = g % f->lgx * 256;
    *y = g / f->lgx * 256;
    *w = imin(256, f->v->bw - *x);
    *h = imin(256, f->v->bh - *y);
}

bool vardct_lf(Frame *f, Bits *b, int g)
{
    static const u8 place[3] = { 1, 0, 2 };
    VarDct *v = f->v;
    int x0, y0, w, h;
    zone(f, g, &x0, &y0, &w, &h);
    if (f->lf) {
        for (int c = 0; c < 3; c++) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            const Plane *q = &f->lf[c];
            v->lf[c].p[(y0 + y) * v->lf[c].stride + x0 + x] = q->p[imin(y0 + y, q->h - 1) * q->stride + imin(x0 + x, q->w - 1)];
        }
        return true;
    }
    float times = 1.f / (float)(1 << bits_get(b, 2));
    Planes p = { .bits = f->im->depth.bits };
    bool ok = true, whole = !(f->hs[0] | f->hs[1] | f->hs[2] | f->vs[0] | f->vs[1] | f->vs[2]);
    for (int i = 0; i < 3 && ok; i++) ok = planes_add(&p, w >> f->hs[place[i]], h >> f->vs[place[i]], f->hs[place[i]], f->vs[place[i]]);
    ok = ok && planes_read(&p, b, &f->tree, 1 + g, 1 << 30) && planes_undo(&p);
    if (ok) {
        float step[3];
        for (int c = 0; c < 3; c++) step[c] = f->lf_step[c] * 65536.f / (float)v->scale / (float)v->lf_quant * times;
        float kx = v->base_x + (float)v->lf_x / v->per, kb = v->base_b + (float)v->lf_b / v->per;
        for (int c = 0; c < 3; c++) {
            const Channel *q = &p.v[place[c]], *light = &p.v[0];
            float k = !whole || c == 1 ? 0 : (c ? kb : kx) * step[1];
            for (int y = 0; y < q->h; y++) {
                float *o = v->lf[c].p + ((y0 >> f->vs[c]) + y) * v->lf[c].stride + (x0 >> f->hs[c]);
                const i32 *s = q->px + y * q->w;
                if (k != 0) { const i32 *l = light->px + y * q->w; for (int x = 0; x < q->w; x++) o[x] = (float)s[x] * step[c] + (float)l[x] * k; }
                else for (int x = 0; x < q->w; x++) o[x] = (float)s[x] * step[c];
            }
        }
        if (v->lf_kinds > 1) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int at[3];
            for (int c = 0; c < 3; c++) {
                const Channel *q = &p.v[place[c]];
                int n = q->px[(y >> f->vs[c]) * q->w + (x >> f->hs[c])];
                at[c] = 0;
                for (int i = 0; i < v->cuts[c]; i++) at[c] += n > v->cut[c][i];
            }
            v->lf_kind[(y0 + y) * v->bw + x0 + x] = (u8)((at[0] * (v->cuts[2] + 1) + at[2]) * (v->cuts[1] + 1) + at[1]);
        }
    }
    planes_free(&p);
    return ok;
}

/* ---- which blocks there are ---- */

bool vardct_blocks(Frame *f, Bits *b, int g)
{
    VarDct *v = f->v;
    int x0, y0, w, h;
    zone(f, g, &x0, &y0, &w, &h);
    int n = (int)bits_get(b, log2_up((u32)(w * h))) + 1, tw = (w + 7) / 8, th = (h + 7) / 8, k = 0;
    Planes p = { .bits = f->im->depth.bits };
    bool ok = planes_add(&p, tw, th, 3, 3) && planes_add(&p, tw, th, 3, 3) && planes_add(&p, n, 2, 0, 0) && planes_add(&p, w, h, 0, 0)
        && planes_read(&p, b, &f->tree, 1 + 2 * f->lgroups + g, 1 << 30) && planes_undo(&p);
    if (ok) {
        for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) {
            size_t at = (size_t)(y0 / 8 + y) * (size_t)v->tw + (size_t)(x0 / 8 + x);
            v->of_x[at] = (signed char)iclamp(p.v[0].px[y * tw + x], -128, 127);
            v->of_b[at] = (signed char)iclamp(p.v[1].px[y * tw + x], -128, 127);
        }
        for (int y = 0; y < h && ok; y++) for (int x = 0; x < w && ok; x++) {
            size_t at = (size_t)(y0 + y) * (size_t)v->bw + (size_t)(x0 + x);
            v->sharp[at] = (u8)(p.v[3].px[y * w + x] & 7);
            if (v->shape[at] != NONE) continue;
            if (k >= n) { ok = false; break; }
            int s = p.v[2].px[k], q = 1 + iclamp(p.v[2].px[n + k], 0, 255);
            k++;
            if (s < 0 || s >= SHAPES) { ok = false; break; }
            int sw = shape_w[s], sh = shape_h[s];
            if (x + sw > w || y + sh > h || (x & 31) + sw > 32 || (y & 31) + sh > 32) { ok = false; break; }
            for (int j = 0; j < sh && ok; j++) for (int i = 0; i < sw; i++) {
                size_t to = at + (size_t)j * (size_t)v->bw + (size_t)i;
                if (v->shape[to] != NONE) { ok = false; break; }
                v->shape[to] = (u8)(s * 2 + (!i && !j));
                v->quant[to] = (u16)q;
            }
        }
    }
    planes_free(&p);
    return ok;
}

/* Steps between means that are too small to be there on purpose are smoothed. */
typedef struct { Frame *f; Plane to[3]; } Smooth;

static void smooth_row(int y, void *ctx)
{
    Smooth *s = ctx;
    VarDct *v = s->f->v;
    float step[3];
    for (int c = 0; c < 3; c++) step[c] = s->f->lf_step[c] * 65536.f / (float)v->scale / (float)v->lf_quant;
    for (int x = 0; x < v->bw; x++) {
        float m[3], a[3], gap = .5f;
        bool edge = !x || !y || x + 1 == v->bw || y + 1 == v->bh;
        for (int c = 0; c < 3; c++) {
            int st = v->lf[c].stride;
            const float *p = v->lf[c].p + y * st + x;
            m[c] = a[c] = *p;
            if (edge) continue;
            a[c] = *p * (1 - 4 * (.20345139757231578f + .0334829185968739f)) + (p[-1] + p[1] + p[-st] + p[st]) * .20345139757231578f + (p[-st - 1] + p[-st + 1] + p[st - 1] + p[st + 1]) * .0334829185968739f;
            gap = fmaxf(gap, fabsf(a[c] - m[c]) / step[c]);
        }
        float k = fmaxf(0, 3 - 4 * gap);
        for (int c = 0; c < 3; c++) s->to[c].p[y * s->to[c].stride + x] = m[c] + (a[c] - m[c]) * k;
    }
}

bool vardct_lf_done(Frame *f)
{
    VarDct *v = f->v;
    if ((f->flags & (FLAG_ROUGH_LF | FLAG_LF_FRAME)) || (f->hs[0] | f->hs[1] | f->hs[2] | f->vs[0] | f->vs[1] | f->vs[2]) || v->bw < 3 || v->bh < 3) return true;
    Smooth s = { .f = f };
    bool ok = true;
    for (int c = 0; c < 3; c++) ok &= plane_new(&s.to[c], v->bw, v->bh);
    if (ok) jobs_for(v->bh, smooth_row, &s);
    for (int c = 0; c < 3; c++) { if (ok) { Plane t = v->lf[c]; v->lf[c] = s.to[c]; s.to[c] = t; } plane_free(&s.to[c]); }
    return ok;
}

/* ---- what each number is worth ---- */

static float times(float v) { return v > 0 ? 1 + v : 1 / (1 - v); }

static float between(float at, const float *band, int n)
{
    if (n == 1) return band[0];
    int i = imin((int)at, n - 2);
    return band[i] * powf(band[i + 1] / band[i], at - (float)i);
}

static void curve(const Curve *k, int c, int r, int w, float *out)
{
    float band[17];
    band[0] = k->v[c][0];
    for (int i = 1; i < k->bands; i++) band[i] = band[i - 1] * times(k->v[c][i]);
    float scale = (float)(k->bands - 1) / (1.41421356237f + 1e-6f), sx = scale / (float)(w - 1), sy = scale / (float)(r - 1);
    for (int y = 0; y < r; y++) for (int x = 0; x < w; x++) out[y * w + x] = between(sqrtf((float)x * sx * (float)x * sx + (float)y * sy * (float)y * sy), band, k->bands);
}

typedef struct { int kind; float own[3][9]; Curve k, k4; } Recipe;
enum { BY_ID = 1, BY_2, BY_4, BY_48, BY_CORNER, BY_CURVE };

static const Curve curve4 = { 4, { { 2200, 0, 0, 0 }, { 392, 0, 0, 0 }, { 112, -.25f, -.25f, -.5f } } };
static const Curve curve48 = { 4, { { 2198.050556016380522f, -.96269623020744692f, -.76194253026666783f, -.6551140670773547f }, { 764.3655248643528689f, -.92630200888366945f, -.9675229603596517f, -.27845290869168118f },
    { 527.107573587542228f, -1.4594385811273854f, -1.450082094097871593f, -1.5843722511996204f } } };

static Recipe usual(int t)
{
#define BIG(m_, x_, y_, b_) { .kind = BY_CURVE, .k = { 8, { { (m_) * (x_), -1.025f, -.78f, -.65012f, -.19041574084286472f, -.20819395464f, -.421064f, -.32733845535848671f }, \
    { (m_) * (y_), -.3041958212306401f, -.3633036457487539f, -.35660379990111464f, -.3443074455424403f, -.33699592683512467f, -.30180866526242109f, -.27321683125358037f }, \
    { (m_) * (b_), -1.2f, -1.2f, -.8f, -.7f, -.7f, -.4f, -.5f } } } }
#define SQUARE(m_) BIG(m_, 26629.073922049845f, 9311.3238710010046f, 4992.2486445538634f)
#define LONG(m_) BIG(m_, 23629.073922049845f, 8611.3238710010046f, 4492.2486445538634f)
    static const Recipe all[TABLES] = {
        { .kind = BY_CURVE, .k = { 6, { { 3150, 0, -.4f, -.4f, -.4f, -2 }, { 560, 0, -.3f, -.3f, -.3f, -.3f }, { 512, -2, -1, 0, -1, -2 } } } },
        { .kind = BY_ID, .own = { { 280, 3160, 3160 }, { 60, 864, 864 }, { 18, 200, 200 } } },
        { .kind = BY_2, .own = { { 3840, 2560, 1280, 640, 480, 300 }, { 960, 640, 320, 180, 140, 120 }, { 640, 320, 128, 64, 32, 16 } } },
        { .kind = BY_4, .own = { { 1, 1 }, { 1, 1 }, { 1, 1 } } },
        { .kind = BY_CURVE, .k = { 7, { { 8996.8725711814115328f, -1.3000777393353804f, -.49424529824571225f, -.439093774457103443f, -.6350101832695744f, -.90177264050827612f, -1.6162099239887414f },
            { 3191.48366296844234752f, -.67424582104194355f, -.80745813428471001f, -.44925837484843441f, -.35865440981033403f, -.31322389111877305f, -.37615025315725483f },
            { 1157.50408145487200256f, -2.0531423165804414f, -1.4f, -.50687130033378396f, -.42708730624733904f, -1.4856834539296244f, -4.9209142884401604f } } } },
        { .kind = BY_CURVE, .k = { 8, { { 15718.40830982518931456f, -1.025f, -.98f, -.9012f, -.4f, -.48819395464f, -.421064f, -.27f },
            { 7305.7636810695983104f, -.8041958212306401f, -.7633036457487539f, -.55660379990111464f, -.49785304658857626f, -.43699592683512467f, -.40180866526242109f, -.27321683125358037f },
            { 3803.53173721215041536f, -3.060733579805728f, -2.0413270132490346f, -2.0235650159727417f, -.5495389509954993f, -.4f, -.4f, -.3f } } } },
        { .kind = BY_CURVE, .k = { 7, { { 7240.7734393502f, -.7f, -.7f, -.2f, -.2f, -.2f, -.5f }, { 1448.15468787004f, -.5f, -.5f, -.5f, -.2f, -.2f, -.2f }, { 506.854140754517f, -1.4f, -.2f, -.5f, -.5f, -1.5f, -3.6f } } } },
        { .kind = BY_CURVE, .k = { 8, { { 16283.2494710648897f, -1.7812845336559429f, -1.6309059012653515f, -1.0382179034313539f, -.85f, -.7f, -.9f, -1.2360638576849587f },
            { 5089.15750884921511936f, -.320049391452786891f, -.35362849922161446f, -.3034f, -.61f, -.5f, -.5f, -.6f }, { 3397.77603275308720128f, -.321327362693153371f, -.34507619223117997f, -.7034f, -.9f, -1, -1, -1.1754605576265209f } } } },
        { .kind = BY_CURVE, .k = { 8, { { 13844.97076442300573f, -.971138f, -.658f, -.42026f, -.22712f, -.2206f, -.226f, -.6f },
            { 4798.964084220744293f, -.61125308982767057f, -.83770786552491361f, -.79014862079498627f, -.2692727459704829f, -.38272769465388551f, -.22924222653091453f, -.20719098826199578f },
            { 1807.236946760964614f, -1.2f, -1.2f, -.7f, -.7f, -.7f, -.4f, -.5f } } } },
        { .kind = BY_48, .own = { { 1 }, { 1 }, { 1 } } },
        { .kind = BY_CORNER, .own = { { 3072, 3072, 256, 256, 256, 414, 0, 0, 0 }, { 1024, 1024, 50, 50, 50, 58, 0, 0, 0 }, { 384, 384, 12, 12, 12, 22, -.25f, -.25f, -.25f } } },
        SQUARE(.9f), LONG(.65f), SQUARE(1.8f), LONG(1.3f), SQUARE(3.6f), LONG(2.6f),
    };
    Recipe r = all[t];
    if (r.kind == BY_4) r.k = curve4;
    if (r.kind == BY_48 || r.kind == BY_CORNER) r.k = curve48;
    if (r.kind == BY_CORNER) r.k4 = curve4;
    return r;
}

static void table_size(int t, int *r, int *w)
{
    int s = table_shape[t];
    *r = imin(shape_w[s], shape_h[s]) * 8;
    *w = imax(shape_w[s], shape_h[s]) * 8;
}

static bool table_make(VarDct *v, int t, const Recipe *q)
{
    static const float at[16] = { 0, 0, .8517778890324296f, 5.37778436506804f, 0, 0, 4.734747904497923f, 5.449245381693219f, 1.6598270267479331f, 4, 7.275749096817861f, 10.423227632456525f, 2.662932286148962f, 7.630657783650829f, 8.962388608184032f, 12.97166202570235f };
    int r, w;
    table_size(t, &r, &w);
    size_t n = (size_t)r * (size_t)w;
    float *all = v->table[t] = mem_realloc(v->table[t], n * 3 * sizeof *all), small[32], four[16];
    for (int c = 0; c < 3; c++) {
        float *o = all + n * (size_t)c;
        const float *k = q->own[c];
        switch (q->kind) {
        case BY_CURVE: curve(&q->k, c, r, w, o); break;
        case BY_ID: for (int i = 0; i < 64; i++) o[i] = k[0]; o[1] = o[8] = k[1]; o[9] = k[2]; break;
        case BY_2:
            for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { int m = imax(x, y); bool both = m < 2 ? x && y : m < 4 ? x > 1 && y > 1 : x > 3 && y > 3; o[y * 8 + x] = k[(m < 2 ? 0 : m < 4 ? 2 : 4) + both]; }
            break;
        case BY_4:
            curve(&q->k, c, 4, 4, four);
            for (int i = 0; i < 64; i++) o[i] = four[(i >> 4) * 4 + (i & 7) / 2];
            o[1] /= k[0]; o[8] /= k[0]; o[9] /= k[1];
            break;
        case BY_48:
            curve(&q->k, c, 4, 8, small);
            for (int i = 0; i < 64; i++) o[i] = small[(i >> 4) * 8 + (i & 7)];
            o[8] /= k[0];
            break;
        case BY_CORNER: {
            float band[4] = { k[5] };
            for (int i = 1; i < 4; i++) band[i] = band[i - 1] * times(k[5 + i]);
            curve(&q->k, c, 4, 8, small);
            curve(&q->k4, c, 4, 4, four);
            o[0] = 1;
            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) if (x > 1 || y > 1) o[y * 16 + x * 2] = between((at[y * 4 + x] - at[2]) * 3 / (at[15] - at[2] + 1e-6f), band, 4);
            for (int y = 0; y < 4; y++) for (int x = 0; x < 8; x++) o[(2 * y + 1) * 8 + x] = small[y * 8 + x];
            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) o[2 * y * 8 + 2 * x + 1] = four[y * 4 + x];
            o[8] = k[0]; o[1] = k[1]; o[16] = k[2]; o[2] = k[3]; o[18] = k[4];
            break;
        }
        }
        for (size_t i = 0; i < n; i++) { if (!(o[i] > 1e-8f && o[i] < 1e8f)) return false; o[i] = 1 / o[i]; }
    }
    return true;
}

static void curve_read(Bits *b, Curve *k)
{
    k->bands = (int)bits_get(b, 4) + 1;
    for (int c = 0; c < 3; c++) { for (int i = 0; i < k->bands; i++) k->v[c][i] = half_read(b); k->v[c][0] *= 64; }
}

static bool tables_read(Frame *f, Bits *b)
{
    static const u8 many[7] = { 0, 3, 6, 2, 1, 9, 0 }, big[7] = { 0, 3, 6, 0, 0, 6, 0 };
    if (bits_get(b, 1)) return true;
    for (int t = 0; t < TABLES; t++) {
        int kind = (int)bits_get(b, 3), r, w;
        table_size(t, &r, &w);
        if (!kind) continue;
        if (kind == 7) {
            float unit = half_read(b);
            Planes p = { .bits = 8 };
            bool ok = unit > 1e-8f && planes_add(&p, r, w, 0, 0) && planes_add(&p, r, w, 0, 0) && planes_add(&p, r, w, 0, 0)
                && planes_read(&p, b, &f->tree, 1 + 3 * f->lgroups + t, 1 << 30) && planes_undo(&p);
            float *o = f->v->table[t] = mem_alloc((size_t)r * (size_t)w * 3 * sizeof *o);
            for (int c = 0; c < 3 && ok; c++) for (int i = 0; i < r * w; i++) { int q = p.v[c].px[i]; if (q <= 0) ok = false; o[c * r * w + i] = unit * (float)q; }
            planes_free(&p);
            if (!ok) return false;
            continue;
        }
        if (kind < BY_CURVE && (r != 8 || w != 8)) return false;
        Recipe q = { .kind = kind };
        for (int c = 0; c < 3; c++) for (int i = 0; i < many[kind]; i++) q.own[c][i] = half_read(b) * (i < big[kind] ? 64 : 1);
        if (kind > BY_2) curve_read(b, &q.k);
        if (kind == BY_CORNER) curve_read(b, &q.k4);
        if (b->over || !table_make(f->v, t, &q)) return false;
    }
    return !b->over;
}

/* ---- in which order they come ---- */

static u16 *order_plain(int o)
{
    int s = order_shape[o], a = imax(shape_w[s], shape_h[s]), c = imin(shape_w[s], shape_h[s]), n = a * 8, log = log2_down((u32)(a / c)), at = a * c;
    u16 *r = mem_alloc((size_t)(a * c) * 64 * sizeof *r);
    for (int d = 0; d < 2 * n - 1; d++)
        for (int j = 0; j < (d < n ? d + 1 : 2 * n - 1 - d); j++) {
            int x = d < n ? j : d - (n - 1) + j, y = d - x;
            if (d & 1) { int t = x; x = y; y = t; }
            if (y & ((1 << log) - 1)) continue;
            y >>= log;
            r[x < a && y < c ? y * a + x : at++] = (u16)(y * n + x);
        }
    return r;
}

static int order_context(u32 v) { return imin(7, v ? log2_down(v) + 1 : 0); }

static bool order_read(Reader *r, const u16 *plain, int skip, int size, u16 *out)
{
    u32 end = reader_get(r, order_context((u32)size)), last = 0;
    if (end > (u32)(size - skip)) return false;
    u16 *left = mem_alloc((size_t)size * sizeof *left);
    memcpy(left, plain, (size_t)size * sizeof *left);
    memcpy(out, plain, (size_t)size * sizeof *out);
    bool ok = true;
    int from = skip;                    /* what is left begins here */
    for (int i = skip; i < skip + (int)end && ok; i++) {
        last = reader_get(r, order_context(last));
        if (last >= (u32)(size - i)) { ok = false; break; }
        out[i] = left[from + (int)last];
        memmove(left + from + 1, left + from, last * sizeof *left);
        from++;
    }
    if (ok) memcpy(out + from, left + from, (size_t)(size - from) * sizeof *out);
    mem_free(left);
    return ok && !r->b->over;
}

bool vardct_hf(Frame *f, Bits *b)
{
    VarDct *v = f->v;
    if (!tables_read(f, b)) return false;
    bool used[TABLES] = { false }, orders[ORDERS] = { false };
    for (int i = 0; i < v->bw * v->bh; i++) if (v->shape[i] != NONE) { used[shape_table[v->shape[i] >> 1]] = true; orders[shape_order[v->shape[i] >> 1]] = true; }
    for (int t = 0; t < TABLES; t++) if (used[t] && !v->table[t]) { Recipe q = usual(t); if (!table_make(v, t, &q)) return false; }
    v->histograms = 1 + (int)bits_get(b, log2_up((u32)f->groups));
    for (int p = 0; p < f->passes; p++) {
        u32 own = bits_pick(b, 0x5F, 0, 0x13, 0, 0, 0, 0, 13);
        Codes c = { 0 };
        Reader r;
        bool ok = true;
        if (own) { if (!codes_read(b, 8, &c)) { codes_free(&c); return false; } reader_start(&r, &c, b, 0); }
        for (int o = 0; o < ORDERS && ok; o++) {
            int s = order_shape[o], n = shape_w[s] * shape_h[s];
            if ((orders[o] || own >> o & 1) && !v->plain[o]) v->plain[o] = order_plain(o);
            for (int k = 0; k < 3 && ok; k++) {
                if (!(own >> o & 1)) { v->pass[p].order[o][k] = v->plain[o]; continue; }
                ok = order_read(&r, v->plain[o], n, n * 64, v->pass[p].order[o][k] = mem_alloc((size_t)n * 64 * sizeof(u16)));
            }
        }
        if (own) { reader_end(&r); codes_free(&c); }
        if (!ok || !codes_read(b, v->histograms * v->kinds * (37 + 458), &v->pass[p].codes)) return false;
    }
    return true;
}

/* ---- the numbers of a group ---- */

void *vardct_group(void)
{
    Group *g = mem_alloc(sizeof *g);
    for (int c = 0; c < 3; c++) { g->coef[c] = mem_alloc(65536 * sizeof(i32)); g->block[c] = mem_alloc(65536 * sizeof(float)); }
    g->t = mem_alloc(65536 * sizeof(float));
    return g;
}

static void group_free(Group *g)
{
    for (int c = 0; c < 3; c++) { mem_free(g->coef[c]); mem_free(g->block[c]); }
    mem_free(g->t);
    mem_free(g);
}

static int block_kind(const VarDct *v, int lf, int q, int order, int c)
{
    int k = 0;
    for (int i = 0; i < v->qcuts; i++) k += q > v->qcut[i];
    return v->kind[(((c < 2 ? c ^ 1 : 2) * 13 + order) * (v->qcuts + 1) + k) * v->lf_kinds + lf];
}

bool vardct_coefs(Frame *f, Bits *b, int g, int pass, void *group)
{
    static const u8 seat[3] = { 1, 0, 2 };
    static const u8 of_place[64] = { 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 15, 16, 16, 17, 17, 18, 18, 19, 19, 20, 20, 21, 21, 22, 22, 23, 23, 23, 23, 24, 24, 24, 24, 25, 25, 25, 25, 26, 26, 26, 26, 27, 27, 27, 27, 28, 28, 28, 28, 29, 29, 29, 29, 30, 30, 30, 30 };
    static const u8 of_left[64] = { 0, 0, 31, 62, 62, 93, 93, 93, 93, 123, 123, 123, 123, 152, 152, 152, 152, 152, 152, 152, 152, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206 };
    const VarDct *v = f->v;
    Group *to = group;
    int x0 = g % f->gx * 32, y0 = g / f->gx * 32, w = imin(32, v->bw - x0), h = imin(32, v->bh - y0), shift = f->shift[pass], at[3] = { 0 };
    u8 many[3][32][32] = { { { 0 } } };
    int first = (int)bits_get(b, log2_up((u32)v->histograms));
    if (first >= v->histograms) return false;
    first *= v->kinds * (37 + 458);
    Reader r;
    reader_start(&r, &v->pass[pass].codes, b, 0);
    bool ok = !b->over;
    for (int y = 0; y < h && ok; y++) for (int x = 0; x < w && ok; x++) {
        size_t i = (size_t)(y0 + y) * (size_t)v->bw + (size_t)(x0 + x);
        if (v->shape[i] == NONE || !(v->shape[i] & 1)) continue;
        int s = v->shape[i] >> 1, sw = shape_w[s], sh = shape_h[s], cover = sw * sh, log = log2_down((u32)cover), size = cover * 64;
        for (int q = 0; q < 3 && ok; q++) {
            int c = seat[q], hs = f->hs[c], vs = f->vs[c], bx = x >> hs, by = y >> vs;
            if (bx << hs != x || by << vs != y) continue;
            int kind = block_kind(v, v->lf_kind[i], v->quant[i], shape_order[s], c);
            int guess = !bx ? by ? many[c][by - 1][0] : 32 : !by ? many[c][0][bx - 1] : (many[c][by - 1][bx] + many[c][by][bx - 1] + 1) / 2;
            guess = imin(guess, 64);
            int n = (int)reader_get(&r, first + (guess < 8 ? guess : 4 + guess / 2) * v->kinds + kind);
            if (n < 0 || n > size - cover) { ok = false; break; }
            for (int j = 0; j < sh && by + j < 32; j++) for (int k = 0; k < sw && bx + k < 32; k++) many[c][by + j][bx + k] = (u8)((n + cover - 1) >> log);
            const u16 *order = v->pass[pass].order[shape_order[s]][c];
            i32 *o = to->coef[c] + at[c];
            int base = first + v->kinds * 37 + 458 * kind, was = n <= size / 16;
            for (int k = cover; k < size && n; k++) {
                u32 u = reader_get(&r, base + (of_left[(n + cover - 1) >> log] + of_place[k >> log]) * 2 + was);
                o[order[k]] += (i32)((u32)signed_of(u) << shift);
                was = u != 0;
                n -= was;
            }
            at[c] += size;
            ok = !b->over && !n;
        }
    }
    reader_end(&r);
    return ok;
}

/* ---- into pixels ---- */

static void two(float *v, int n)
{
    float t[64];
    memcpy(t, v, sizeof t);
    int k = n / 2;
    for (int y = 0; y < k; y++) for (int x = 0; x < k; x++) {
        float a = v[y * 8 + x], b = v[y * 8 + k + x], c = v[(y + k) * 8 + x], d = v[(y + k) * 8 + k + x];
        t[y * 16 + x * 2] = a + b + c + d; t[y * 16 + x * 2 + 1] = a + b - c - d; t[y * 16 + 8 + x * 2] = a - b + c - d; t[y * 16 + 9 + x * 2] = a - b - c + d;
    }
    memcpy(v, t, sizeof t);
}

static void shape_pixels(int s, float *in, float *o, int st, float *t)
{
    float q[32];
    float a = in[0], b = in[1], c = in[8], d = in[9], four[4] = { a + b + c + d, a + b - c - d, a - b + c - d, a - b - c + d };
    if (s == 1) {
        for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) {
            float sum = 0, *p = o + y * 4 * st + x * 4;
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) if (i || j) sum += in[(y + j * 2) * 8 + x + i * 2];
            float m = four[y * 2 + x] - sum / 16;
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) p[j * st + i] = in[(y + j * 2) * 8 + x + i * 2] + m;
            p[st + 1] = m;
            p[0] = in[(y + 2) * 8 + x + 2] + m;
        }
    } else if (s == 2) {
        two(in, 2); two(in, 4); two(in, 8);
        for (int y = 0; y < 8; y++) memcpy(o + y * st, in + y * 8, 8 * sizeof *o);
    } else if (s == 3) {
        for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) {
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) q[j * 4 + i] = in[(y + j * 2) * 8 + x + i * 2];
            q[0] = four[y * 2 + x];
            dct_back(q, 4, 4, o + y * 4 * st + x * 4, st, t);
        }
    } else if (s == 12 || s == 13) {
        for (int y = 0; y < 2; y++) {
            for (int j = 0; j < 4; j++) for (int i = 0; i < 8; i++) q[j * 8 + i] = in[(y + j * 2) * 8 + i];
            q[0] = y ? a - c : a + c;
            if (s == 12) dct_back(q, 4, 8, o + y * 4 * st, st, t); else dct_back(q, 8, 4, o + y * 4, st, t);
        }
    } else {                                    /* a corner */
        int right = (s - 14) & 1, low = (s - 14) >> 1;
        float p[16] = { 0 };
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { float k = i || j ? in[j * 16 + i * 2] : (a + b + c) * 4; for (int n = 0; n < 16; n++) p[n] += k * jxl_corner[j * 4 + i][n]; }
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) o[(low * 4 + j) * st + right * 4 + i] = p[(low ? 3 - j : j) * 4 + (right ? 3 - i : i)];
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) q[j * 4 + i] = in[j * 16 + i * 2 + 1];
        q[0] = a + c - b;
        dct_back(q, 4, 4, o + low * 4 * st + (right ? 0 : 4), st, t);
        for (int j = 0; j < 4; j++) for (int i = 0; i < 8; i++) q[j * 8 + i] = in[(1 + j * 2) * 8 + i];
        q[0] = a - c;
        dct_back(q, 4, 8, o + (low ? 0 : 4) * st, st, t);
    }
}

/* The lowest ones come from the means of its blocks. */
static void lowest(const Plane *lf, int bx, int by, int sw, int sh, float *o)
{
    const float *m = lf->p + by * lf->stride + bx;
    float k[32 * 32], ry[32], rx[32];
    if (sw == 1 && sh == 1) { o[0] = *m; return; }
    dct_small(m, lf->stride, sh, sw, k);
    for (int pass = 0; pass < 2; pass++) {
        int n = pass ? sw : sh;
        for (int i = 0; i < n; i++) (pass ? rx : ry)[i] = i ? (float)(8 * sin(3.14159265358979323846 * i / (16 * n)) / sin(3.14159265358979323846 * i / (2 * n))) : 1;
    }
    for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) o[sh >= sw ? x * sh * 8 + y : y * sw * 8 + x] = k[y * sw + x] * ry[y] * rx[x];
}

void vardct_pixels(Frame *f, int g, void *group)
{
    const VarDct *v = f->v;
    Group *from = group;
    const float *near1 = f->im->quant;
    int x0 = g % f->gx * 32, y0 = g / f->gx * 32, w = imin(32, v->bw - x0), h = imin(32, v->bh - y0), at[3] = { 0 };
    bool whole = !(f->hs[0] | f->hs[1] | f->hs[2] | f->vs[0] | f->vs[1] | f->vs[2]);
    float dim[3] = { powf(.8f, (float)f->xq - 2), 1, powf(.8f, (float)f->bq - 2) };
    for (int y = 0; y < h && !f->bad; y++) for (int x = 0; x < w; x++) {
        size_t i = (size_t)(y0 + y) * (size_t)v->bw + (size_t)(x0 + x);
        if (v->shape[i] == NONE || !(v->shape[i] & 1)) continue;
        int s = v->shape[i] >> 1, sw = shape_w[s], sh = shape_h[s], n = sw * sh * 64;
        size_t t = (size_t)((y0 + y) / 8) * (size_t)v->tw + (size_t)((x0 + x) / 8);
        float unit = 65536.f / (float)v->scale / (float)v->quant[i];
        bool there[3];
        for (int c = 0; c < 3; c++) {
            there[c] = !(x & ((1 << f->hs[c]) - 1)) && !(y & ((1 << f->vs[c]) - 1));
            if (!there[c]) continue;
            const i32 *q = from->coef[c] + at[c];
            const float *worth = v->table[shape_table[s]] + n * c;
            float *o = from->block[c], k = unit * dim[c], one = near1[c], rest = near1[3];
            for (int j = 0; j < n; j++) {
                int a = q[j];
                o[j] = !a ? 0 : (a == 1 ? one : a == -1 ? -one : (float)a - rest / (float)a) * worth[j] * k;
            }
            at[c] += n;
        }
        if (whole) {
            float kx = v->base_x + (float)v->of_x[t] / v->per, kb = v->base_b + (float)v->of_b[t] / v->per;
            const float *l = from->block[1];
            float *a = from->block[0], *c = from->block[2];
            for (int j = 0; j < n; j++) { a[j] += l[j] * kx; c[j] += l[j] * kb; }
        }
        for (int c = 0; c < 3; c++) {
            if (!there[c]) continue;
            int bx = (x0 + x) >> f->hs[c], by = (y0 + y) >> f->vs[c];
            Plane *p = &f->color[c];
            float *o = p->p + by * 8 * p->stride + bx * 8, *k = from->block[c];
            lowest(&v->lf[c], bx, by, sw, sh, k);
            if ((s > 0 && s < 4) || (s > 11 && s < 18)) shape_pixels(s, k, o, p->stride, from->t);
            else dct_back(k, sh * 8, sw * 8, o, p->stride, from->t);
        }
    }
    /* how much to smooth each one */
    if (f->edges) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        size_t i = (size_t)(y0 + y) * (size_t)v->bw + (size_t)(x0 + x);
        if (v->shape[i] == NONE) continue;
        float s = f->edge_quant / ((float)v->scale / 65536.f * (float)v->quant[i] * -1.1715728752538099024f) * f->sharp[v->sharp[i]];
        f->sigma[(size_t)(y0 + y) * (size_t)f->sw + (size_t)(x0 + x)] = 1 / fminf(s, -1e-4f);
    }
    group_free(from);
}
