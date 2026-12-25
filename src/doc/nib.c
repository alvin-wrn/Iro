#include "doc/nib.h"
#include "doc/tip.h"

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
void nib_free(Nib *n) { if (n && !InterlockedDecrement(&n->refs)) mem_free(n); }

static Nib *copy(const Nib *n)
{
    Nib *c = nib_new(n->w, n->h);
    memcpy(c->at, n->at, (size_t)n->w * (size_t)n->h);
    nib_settle(c);
    return c;
}

Nib *nib_own(Nib **n)
{
    if ((*n)->refs > 1) {
        Nib *c = copy(*n);
        nib_free(*n);
        *n = c;
    }
    return *n;
}

bool nib_same(const Nib *a, const Nib *b)
{
    return a == b || (a && b && a->w == b->w && a->h == b->h && !memcmp(a->at, b->at, (size_t)a->w * (size_t)a->h));
}

static int edge(const Nib *n, int per, float (*to)[4], int cap, float *farthest);

void nib_settle(Nib *n)
{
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
    nib_settle(o);
    return o;
}

void nib_invert(Nib *n)
{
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
    int many = edge(n, iclamp(64 / imax(n->w, n->h), 1, 8), to, cap, NULL);
    for (int i = 0; i < imin(many, cap); i++) for (int k = 0; k < 4; k++) to[i][k] /= n->reach;
    return many;
}