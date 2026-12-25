#include "doc/nib.h"
#include "doc/pieces.h"
#include "doc/tip.h"
#include "gfx/trace.h"

Nib *nib_new(int w, int h)
{
    w = iclamp(w, 1, NIB_MOST);
    h = iclamp(h, 1, NIB_MOST);
    Nib *n = mem_alloc(sizeof *n + (size_t)w * (size_t)h);
    n->refs = 1;
    n->w = w;
    n->h = h;
    nib_settle(n);
    return n;
}

Nib *nib_ref(Nib *n) { if (n) InterlockedIncrement(&n->refs); return n; }
void nib_free(Nib *n) {
    if (!n || InterlockedDecrement(&n->refs)) return;
    form_free(n->form);
    mem_free(n);
}

Nib *nib_copy(const Nib *n)
{
    Nib *c = nib_new(n->w, n->h);
    memcpy(c->at, n->at, (size_t)n->w * (size_t)n->h);
    c->form = form_ref(n->form);
    c->x0 = n->x0;
    c->y0 = n->y0;
    c->cell = n->cell;
    c->cx = n->cx;
    c->cy = n->cy;
    c->reach = n->reach;
    return c;
}

Nib *nib_own(Nib **n)
{
    if ((*n)->refs > 1) {
        Nib *c = nib_copy(*n);
        nib_free(*n);
        *n = c;
    }
    return *n;
}

bool nib_same(const Nib *a, const Nib *b)
{
    return a == b || (a && b && a->w == b->w && a->h == b->h && !a->form == !b->form && (!a->form || (a->x0 == b->x0 && a->y0 == b->y0 && a->cell == b->cell && form_same(a->form, b->form))) && !memcmp(a->at, b->at, (size_t)a->w * (size_t)a->h));
}

static int edge(const Nib *n, int per, float (*to)[4], int cap, float *farthest);

void nib_settle(Nib *n)
{
    if (n->form) {
        double box[4], reach;
        bool any = pieces_box(n->form, box, &reach);
        n->cx = any ? (float)(((box[0] + box[2]) / 2 - n->x0) / n->cell) : (float)n->w / 2;
        n->cy = any ? (float)(((box[1] + box[3]) / 2 - n->y0) / n->cell) : (float)n->h / 2;
        n->reach = (float)(reach / n->cell);
        return;
    }
    int x0 = n->w, y0 = n->h, x1 = -1, y1 = -1;
    for (int y = 0; y < n->h; y++) for (int x = 0; x < n->w; x++) {
        if (!n->at[y * n->w + x]) continue;
        x0 = imin(x0, x); x1 = imax(x1, x);
        y0 = imin(y0, y); y1 = imax(y1, y);
    }
    n->cx = (float)n->w / 2;
    n->cy = (float)n->h / 2;
    n->reach = 0;
    if (x1 < 0) return;
    n->cx = (float)(x0 + x1 + 1) / 2;
    n->cy = (float)(y0 + y1 + 1) / 2;
    edge(n, n->w * n->h > 96 * 96 ? 2 : 4, NULL, 0, &n->reach);
}

/* Of each new point, what was under it; it paints if at least half of that did. */
Nib *nib_resize(const Nib *n, int w, int h)
{
    Nib *o = nib_new(w, h);
    w = o->w;
    h = o->h;
    double kx = (double)n->w / w, ky = (double)n->h / h;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        double x0 = x * kx, x1 = x0 + kx, y0 = y * ky, y1 = y0 + ky, in = 0, sum = 0;
        for (int j = (int)y0; j < n->h && j < y1; j++) for (int i = (int)x0; i < n->w && i < x1; i++) {
            u8 v = n->at[j * n->w + i];
            double part = (fmin(x1, i + 1) - fmax(x0, i)) * (fmin(y1, j + 1) - fmax(y0, j));
            if (v && part > 0) { in += part; sum += part * v; }
        }
        if (in >= kx * ky * .4999) o->at[y * w + x] = (u8)fmax(1, sum / in + .5);
    }
    nib_settle(o);
    return o;
}

Nib *nib_turn(const Nib *n)
{
    Nib *o = nib_new(n->h, n->w);
    for (int y = 0; y < n->h; y++) for (int x = 0; x < n->w; x++) o->at[x * o->w + n->h - 1 - y] = n->at[y * n->w + x];
    if (n->form) {
        o->form = form_new(n->form);
        for (int i = 0; i < n->form->nodes; i++) for (int k = 0; k < 3; k++) {
            const double *p = n->form->node[i].p[k];
            o->form->node[i].p[k][0] = -p[1];
            o->form->node[i].p[k][1] = p[0];
        }
        o->cell = n->cell;
        o->x0 = -(n->y0 + n->h * n->cell);
        o->y0 = n->x0;
    }
    nib_settle(o);
    return o;
}

void nib_invert(Nib *n)
{
    if (n->form) { for (int i = 0; i < n->w * n->h; i++) if (n->at[i]) n->at[i] = (u8)imax(1, 255 - n->at[i]); return; }
    for (int i = 0; i < n->w * n->h; i++) n->at[i] = 255 - n->at[i];
    nib_settle(n);
}

/* ---- made at once ---- */

const char *nib_shape_id(int s)
{
    static const char *const more[] = { "square", "diamond", "triangle", "star", "flat", "spray" };
    return s < TIP_SHAPES ? tip_ids[s] : more[s - TIP_SHAPES];
}

#define LEAST 13                        /* of 64: with less of it inside, a point would only make the shape seem larger */

/* Is that place of the box from -1 to 1 in it? */
static bool inside(int s, float x, float y)
{
    switch (s) {
    case TIP_HARD: return x * x + y * y <= 1;
    case NIB_SQUARE: return true;
    case NIB_DIAMOND: return fabsf(x) + fabsf(y) <= 1;
    case NIB_TRIANGLE: return fabsf(x) <= (y + 1) / 2;
    case NIB_FLAT: return fabsf(x + y) <= 1.75f && fabsf(x - y) <= .3f;
    case NIB_STAR: {
        float a = atan2f(x, -y), r = hypotf(x, y), part = 2 * IRO_PI / 5;
        a = fabsf(a - part * floorf(a / part + .5f));       /* from its nearest point */
        /* the side from the point, at 1, to the inner corner, at .42 */
        float cx = .42f * cosf(part / 2), cy = .42f * sinf(part / 2), px = r * cosf(a), py = r * sinf(a);
        return (px - 1) * cy - py * (cx - 1) <= 0;
    }
    default: return false;
    }
}

static u32 chance(u32 *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }

Nib *nib_shape(int s, int w, int h)
{
    Nib *n = nib_new(w, h);
    w = n->w;
    h = n->h;
    float table[TIP_TABLE + 1];
    if (s < TIP_SHAPES) { BrushTip t = tip_like((TipShape)s); tip_table(&t, table); }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float u = (2 * (float)x + 1) / (float)w - 1, v = (2 * (float)y + 1) / (float)h - 1, r = hypotf(u, v);
        u8 *to = &n->at[y * w + x];
        if (s >= TIP_SHAPES || s == TIP_HARD) {         /* at its edge, as much as is in it */
            int in = 0;
            for (int k = 0; k < 64; k++) in += inside(s, u + ((float)(k % 8) - 3.5f) / 4 / (float)w, v + ((float)(k / 8) - 3.5f) / 4 / (float)h);
            *to = in < LEAST ? 0 : (u8)(in * 255 / 64);
        }
        else if (r < 1) *to = (u8)(table[(int)(r * TIP_TABLE)] * 255 + .5f);
    }
    if (s == NIB_SPRAY) {               /* always the same one; more of it near the middle */
        u32 seed = 0x9E3779B9u;
        int area = w * h, many = imax(3, area / 9);
        for (int i = 0; i < many; i++) {
            float a = (float)(chance(&seed) % 4096) / 4096 * 2 * IRO_PI, r = powf((float)(chance(&seed) % 4096) / 4096, .7f);
            int x = (int)((cosf(a) * r + 1) / 2 * (float)w), y = (int)((sinf(a) * r + 1) / 2 * (float)h);
            n->at[iclamp(y, 0, h - 1) * w + iclamp(x, 0, w - 1)] = (u8)(90 + chance(&seed) % 166);
        }
    }
    nib_settle(n);
    return n;
}

/* ---- by hand ---- */

static void mark(Nib *n, int x, int y, u8 v, int mirror)
{
    for (int k = 0; k < 4; k++) {
        if (k & ~mirror) continue;
        int px = k & NIB_SIDES ? n->w - 1 - x : x, py = k & NIB_ENDS ? n->h - 1 - y : y;
        if (px >= 0 && py >= 0 && px < n->w && py < n->h) n->at[py * n->w + px] = v;
    }
}

static void fill(Nib *n, int x, int y, u8 v)
{
    if (x < 0 || y < 0 || x >= n->w || y >= n->h) return;
    u8 was = n->at[y * n->w + x];
    if (was == v) return;
    VEC(int) left = { 0 };
    n->at[y * n->w + x] = v;
    vec_push(&left, y * n->w + x);
    while (left.n) {
        int i = left.v[--left.n], cx = i % n->w, cy = i / n->w;
        const int to[4][2] = { { cx - 1, cy }, { cx + 1, cy }, { cx, cy - 1 }, { cx, cy + 1 } };
        for (int k = 0; k < 4; k++) {
            int px = to[k][0], py = to[k][1], q = py * n->w + px;
            if (px < 0 || py < 0 || px >= n->w || py >= n->h || n->at[q] != was) continue;
            n->at[q] = v;
            vec_push(&left, q);
        }
    }
    vec_free(&left);
}

/* How much of that point is in it, of 1: that is what makes a circle look like one. */
static float of_oval(int x, int y, int x0, int y0, int x1, int y1)
{
    float rx = (float)(x1 - x0 + 1) / 2, ry = (float)(y1 - y0 + 1) / 2;
    int in = 0;
    for (int k = 0; k < 64; k++) {
        float u = ((float)(x - x0) + ((float)(k % 8) + .5f) / 8 - rx) / rx, v = ((float)(y - y0) + ((float)(k / 8) + .5f) / 8 - ry) / ry;
        in += u * u + v * v <= 1;
    }
    return in < LEAST ? 0 : (float)in / 64;
}

static bool in_oval(int x, int y, int x0, int y0, int x1, int y1)
{
    float rx = (float)(x1 - x0 + 1) / 2, ry = (float)(y1 - y0 + 1) / 2;
    float u = ((float)x + .5f - (float)x0 - rx) / rx, v = ((float)y + .5f - (float)y0 - ry) / ry;
    return x >= x0 && x <= x1 && y >= y0 && y <= y1 && u * u + v * v <= 1;
}

void nib_draw(Nib *n, NibFigure f, int x0, int y0, int x1, int y1, u8 v, bool full, int mirror)
{
    if (f == NIB_FILL) {
        for (int k = 0; k < 4; k++) if (!(k & ~mirror)) fill(n, k & NIB_SIDES ? n->w - 1 - x0 : x0, k & NIB_ENDS ? n->h - 1 - y0 : y0, v);
    } else if (f == NIB_LINE) {
        int dx = abs(x1 - x0), dy = abs(y1 - y0), many = imax(dx, dy);
        for (int i = 0; i <= many; i++) {
            float t = many ? (float)i / (float)many : 0;
            mark(n, (int)floorf((float)x0 + (float)(x1 - x0) * t + .5f), (int)floorf((float)y0 + (float)(y1 - y0) * t + .5f), v, mirror);
        }
    } else {
        int a = imin(x0, x1), b = imin(y0, y1), c = imax(x0, x1), d = imax(y0, y1);
        for (int y = imax(b, 0); y <= imin(d, n->h - 1); y++) for (int x = imax(a, 0); x <= imin(c, n->w - 1); x++) {
            bool in = f == NIB_BOX || in_oval(x, y, a, b, c, d);
            if (in && !full) in = f == NIB_BOX ? x == a || x == c || y == b || y == d
                : !(in_oval(x - 1, y, a, b, c, d) && in_oval(x + 1, y, a, b, c, d) && in_oval(x, y - 1, a, b, c, d) && in_oval(x, y + 1, a, b, c, d));
            float part = f == NIB_OVAL && full ? of_oval(x, y, a, b, c, d) : in;
            if (part <= 0) continue;
            u8 was = n->at[y * n->w + x];
            mark(n, x, y, (u8)((float)was + ((float)v - (float)was) * part + .5f), mirror);
        }
    }
    nib_settle(n);
}

/* ---- the blot ---- */

/* Of the three nearest points one way, how much of each, and how that changes. Between a
   quadratic spline, that makes round what goes by steps, and straight lines, that do not
   lose a point that is alone. */
static void weigh(float u, float w[3], float d[3])
{
    float a = .5f - u, b = .5f + u;
    w[0] = (.5f * a * a + fmax2(0, -u)) / 2;
    w[1] = (.75f - u * u + 1 - fabsf(u)) / 2;
    w[2] = (.5f * b * b + fmax2(0, u)) / 2;
    d[0] = (-a - (u < 0)) / 2;
    d[1] = (-2 * u + (u < 0 ? 1.f : -1.f)) / 2;
    d[2] = (b + (u >= 0)) / 2;
}
float nib_field(const Nib *n, float x, float y, float grow[2], float *paints)
{
    int cx = (int)floorf(x), cy = (int)floorf(y);
    float u = x - (float)cx - .5f, v = y - (float)cy - .5f, in = 0, gx = 0, gy = 0, sum = 0;
    float wx[3], dx[3], wy[3], dy[3];
    weigh(u, wx, dx);
    weigh(v, wy, dy);
    for (int j = 0; j < 3; j++) {
        int py = cy + j - 1;
        if (py < 0 || py >= n->h) continue;
        for (int i = 0; i < 3; i++) {
            int px = cx + i - 1;
            u8 k = px < 0 || px >= n->w ? 0 : n->at[py * n->w + px];
            if (!k) continue;
            float w = wx[i] * wy[j];
            in += w;
            gx += dx[i] * wy[j];
            gy += wx[i] * dy[j];
            sum += w * (float)k;
        }
    }
    if (grow) { grow[0] = gx; grow[1] = gy; }
    if (paints) *paints = in > 0 ? sum / in / 255 : 0;
    return in;
}

/* In points from the centre. per: places looked at in each point, each way. */
static int edge(const Nib *n, int per, float (*to)[4], int cap, float *farthest)
{
    int w = (n->w + 2) * per + 1, h = (n->h + 2) * per + 1, many = 0;
    float *f = mem_alloc((size_t)w * (size_t)h * sizeof *f), most = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) f[y * w + x] = nib_field(n, (float)x / (float)per - 1, (float)y / (float)per - 1, NULL, NULL) - NIB_EDGE;
    for (int y = 0; y + 1 < h; y++) for (int x = 0; x + 1 < w; x++) {
        const float a = f[y * w + x], b = f[y * w + x + 1], c = f[(y + 1) * w + x + 1], d = f[(y + 1) * w + x];
        if ((a > 0) == (b > 0) && (b > 0) == (c > 0) && (c > 0) == (d > 0)) continue;
        float p[4][2];
        int k = 0;                      /* where it crosses each side, in order around it */
        if ((a > 0) != (b > 0)) { p[k][0] = a / (a - b); p[k++][1] = 0; }
        if ((b > 0) != (c > 0)) { p[k][0] = 1; p[k++][1] = b / (b - c); }
        if ((c > 0) != (d > 0)) { p[k][0] = d / (d - c); p[k++][1] = 1; }
        if ((d > 0) != (a > 0)) { p[k][0] = 0; p[k++][1] = a / (a - d); }
        for (int i = 0; i < k; i++) {
            p[i][0] = ((float)x + p[i][0]) / (float)per - 1 - n->cx;
            p[i][1] = ((float)y + p[i][1]) / (float)per - 1 - n->cy;
            most = fmax2(most, hypotf(p[i][0], p[i][1]));
        }
        bool other = k == 4 && ((a + b + c + d > 0) == (a > 0));        /* which two go together */
        for (int i = 0; i < k; i += 2, many++) {
            if (many >= cap) continue;
            const float *s = p[other ? i + 1 : i], *e = p[other ? (i + 2) % 4 : i + 1];
            to[many][0] = s[0]; to[many][1] = s[1]; to[many][2] = e[0]; to[many][3] = e[1];
        }
    }
    mem_free(f);
    if (farthest) *farthest = most;
    return many;
}

int nib_outline(const Nib *n, float (*to)[4], int cap)
{
    if (n->reach <= 0) return 0;
    if (n->form) {
        double wide = nib_wide(n), cx = n->x0 + n->cx * n->cell, cy = n->y0 + n->cy * n->cell;
        int all = pieces_edges(n->form, (float)(wide * .002), to, cap);
        for (int i = 0; i < imin(all, cap); i++) for (int k = 0; k < 4; k++) to[i][k] = (float)((to[i][k] - (k & 1 ? cy : cx)) / wide);
        return all;
    }
    int many = edge(n, iclamp(64 / imax(n->w, n->h), 1, 8), to, cap, NULL);
    for (int i = 0; i < imin(many, cap); i++) for (int k = 0; k < 4; k++) to[i][k] /= n->reach;
    return many;
}

/* ---- with curves ---- */

#define USUAL 64                        /* points along its longer side */

static u8 near_one(const Nib *n, int x, int y)
{
    for (int r = 0; r < 8; r++) {
        int best = 1 << 20;
        u8 v = 0;
        for (int j = imax(0, y - r); j <= imin(n->h - 1, y + r); j++) for (int i = imax(0, x - r); i <= imin(n->w - 1, x + r); i++) {
            int d = (i - x) * (i - x) + (j - y) * (j - y);
            if (n->at[j * n->w + i] && d < best) { best = d; v = n->at[j * n->w + i]; }
        }
        if (v) return v;
    }
    return 255;
}

Nib *nib_curved(Form *f, const Nib *tones)
{
    double box[4], reach, cell, x0, y0;
    if (!pieces_box(f, box, &reach)) { box[0] = box[1] = -1; box[2] = box[3] = 1; }
    double size = fmax(box[2] - box[0], box[3] - box[1]);
    bool like = tones && tones->cell > 0, same = like && size / tones->cell >= 20 && size / tones->cell <= 160;
    if (same) {                         /* the same points, and more of them where they are needed: nothing is lost */
        cell = tones->cell;
        x0 = tones->x0 + floor((box[0] - tones->x0) / cell + 1e-4) * cell;
        y0 = tones->y0 + floor((box[1] - tones->y0) / cell + 1e-4) * cell;
    } else {
        cell = size / USUAL;
        x0 = box[0] - (ceil((box[2] - box[0]) / cell - 1e-6) * cell - (box[2] - box[0])) / 2;
        y0 = box[1] - (ceil((box[3] - box[1]) / cell - 1e-6) * cell - (box[3] - box[1])) / 2;
    }
    Nib *n = nib_new((int)fmax(1, ceil((box[2] - x0) / cell - 1e-4)), (int)fmax(1, ceil((box[3] - y0) / cell - 1e-4)));
    n->form = f;
    n->x0 = x0;
    n->y0 = y0;
    n->cell = cell;
    int w = n->w * 2, h = n->h * 2;
    u8 *in = mem_alloc((size_t)w * (size_t)h);
    pieces_mask(f, 2 / cell, -x0 * 2 / cell, -y0 * 2 / cell, (Mask){ in, w, h, w });
    int ox = same ? (int)floor((x0 - tones->x0) / cell + .5) : 0, oy = same ? (int)floor((y0 - tones->y0) / cell + .5) : 0;
    for (int y = 0; y < n->h; y++) for (int x = 0; x < n->w; x++) {
        const u8 *q = in + y * 2 * w + x * 2;
        if (!q[0] && !q[1] && !q[w] && !q[w + 1]) continue;
        u8 v = 255;
        if (same) v = near_one(tones, x + ox, y + oy);
        else if (like) {
            float px = (float)((x0 + (x + .5) * cell - tones->x0) / tones->cell), py = (float)((y0 + (y + .5) * cell - tones->y0) / tones->cell), paints;
            v = nib_field(tones, px, py, NULL, &paints) > 0 ? (u8)iclamp((int)(paints * 255 + .5f), 1, 255) : near_one(tones, (int)floorf(px), (int)floorf(py));
        }
        n->at[y * n->w + x] = v;
    }
    mem_free(in);
    nib_settle(n);
    return n;
}

static void corner(Path *p, const float (*at)[2], int n)
{
    for (int i = 0; i < n; i++) if (i) path_line(p, at[i][0], at[i][1]); else path_move(p, at[i][0], at[i][1]);
    path_close(p);
}

Nib *nib_ready(int s)
{
    Form *f = form_new(NULL);
    Path p = { .keep = true };
    Nib *tones = NULL;
    path_reset(&p, .01f);
    if (s < TIP_SHAPES) {
        form_add_circle(f, 0, 0, 1);
        if (s != TIP_HARD) {
            float table[TIP_TABLE + 1];
            BrushTip t = tip_like((TipShape)s);
            tip_table(&t, table);
            tones = nib_new(USUAL, USUAL);
            tones->x0 = tones->y0 = -1;
            tones->cell = 2. / USUAL;
            for (int y = 0; y < USUAL; y++) for (int x = 0; x < USUAL; x++) {
                float r = hypotf(((float)x + .5f) * 2 / USUAL - 1, ((float)y + .5f) * 2 / USUAL - 1);
                tones->at[y * USUAL + x] = (u8)fmax2(1, table[(int)(fmin2(r, 1) * TIP_TABLE)] * 255 + .5f);
            }
        }
    } else switch (s) {
    case NIB_SQUARE: corner(&p, (const float[4][2]){ { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }, 4); break;
    case NIB_DIAMOND: corner(&p, (const float[4][2]){ { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } }, 4); break;
    case NIB_TRIANGLE: corner(&p, (const float[3][2]){ { 0, -1 }, { 1, 1 }, { -1, 1 } }, 3); break;
    case NIB_FLAT: corner(&p, (const float[4][2]){ { -.725f, -1.025f }, { 1.025f, .725f }, { .725f, 1.025f }, { -1.025f, -.725f } }, 4); break;
    case NIB_STAR: {
        float at[10][2];
        for (int i = 0; i < 10; i++) { float a = (float)i * IRO_PI / 5, r = i & 1 ? .42f : 1; at[i][0] = sinf(a) * r; at[i][1] = -cosf(a) * r; }
        corner(&p, (const float (*)[2])at, 10);
        break;
    }
    default: {                          /* always the same one; more of it near the middle */
        u32 seed = 0x9E3779B9u;
        tones = nib_new(USUAL, USUAL);
        tones->x0 = tones->y0 = -1;
        tones->cell = 2. / USUAL;
        memset(tones->at, 255, USUAL * USUAL);
        for (int i = 0; i < 230; i++) {
            float a = (float)(chance(&seed) % 4096) / 4096 * 2 * IRO_PI, r = powf((float)(chance(&seed) % 4096) / 4096, .7f), size = .016f + (float)(chance(&seed) % 256) / 256 * .02f;
            float x = cosf(a) * r * (1 - size), y = sinf(a) * r * (1 - size);
            u8 v = (u8)(90 + chance(&seed) % 166);
            form_add_circle(f, x, y, size);
            for (int j = -1; j < 2; j++) for (int k = -1; k < 2; k++) tones->at[iclamp((int)((y + 1) / 2 * USUAL) + j, 0, USUAL - 1) * USUAL + iclamp((int)((x + 1) / 2 * USUAL) + k, 0, USUAL - 1)] = v;
        }
    }
    }
    form_take(f, &p, 1, 1, 0, 0);
    path_free(&p);
    Nib *n = nib_curved(f, tones);
    nib_free(tones);
    return n;
}

Nib *nib_traced(const Nib *n)
{
    if (n->form) return nib_ref((Nib *)n);
    for (int s = 0; s < NIB_SHAPES; s++) {
        Nib *m = nib_shape(s, n->w, n->h);
        bool is = nib_same(m, n);
        nib_free(m);
        if (is) return nib_ready(s);
    }
    Form *f = form_new(NULL);
    if (n->reach <= 0) return nib_curved(f, NULL);
    Nib *tones = nib_copy(n);
    tones->cell = 1 / n->reach;
    tones->x0 = -n->cx / n->reach;
    tones->y0 = -n->cy / n->reach;
    int per = iclamp(512 / imax(n->w, n->h), 2, 12), w = (n->w + 2) * per, h = (n->h + 2) * per;
    float *v = mem_alloc((size_t)w * (size_t)h * sizeof *v);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) v[y * w + x] = nib_field(n, ((float)x + .5f) / (float)per - 1, ((float)y + .5f) / (float)per - 1, NULL, NULL);
    Path p = { .keep = true };
    path_reset(&p, .01f);
    trace_edges(v, w, h, NIB_EDGE, .5f, &p);
    double k = tones->cell / per;
    form_take(f, &p, k, k, tones->x0 - tones->cell, tones->y0 - tones->cell);
    pieces_arrange(f);
    path_free(&p);
    mem_free(v);
    Nib *o = nib_curved(f, tones);
    nib_free(tones);
    return o;
}
