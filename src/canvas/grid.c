#include "canvas/grid.h"
#include "canvas/assist.h"

#define PHI GOLDEN
#define TURNS SPIRAL_TURNS
#define STEPS 32                /* pieces in each */

static u32 color(float k) { return color_alpha(assist.grid_color, fmin2(1, k * (float)assist.grid_strength / 100)); }

/* ---- the grid ---- */

static void lines(const Canvas *c, bool vertical, Rect see)
{
    double part = assist.grid_step / assist.grid_parts;
    float k = view_now.zoom * (vertical ? view_aspect() : 1), least = dp(6);
    int every = imax(1, (int)assist.grid_parts);
    if ((float)part * k < least) { part = assist.grid_step; every = 1; }
    while ((float)part * k < least) part *= 2;                  /* far away: one of every two, or four... */
    int size = vertical ? c->w : c->h;
    double first = 1e18, last = -1e18;
    for (int i = 0; i < 4; i++) {
        float x = i & 1 ? see.x1 : see.x0, y = i & 2 ? see.y1 : see.y0;
        double v = vertical ? view_back_x(x, y) : view_back_y(x, y);
        first = fmin(first, v);
        last = fmax(last, v);
    }
    for (int i = imax(1, (int)floor(first / part)); i * part < size && i * part <= last; i++) {
        u32 k_ = color(i % every ? .45f : 1);
        double a = i * part, x1 = vertical ? a : c->w, y1 = vertical ? c->h : a;
        if (view_now.angle) { draw_line(view_x(vertical ? a : 0, vertical ? 0 : a), view_y(vertical ? a : 0, vertical ? 0 : a), view_x(x1, y1), view_y(x1, y1), 1, k_); continue; }
        float v = floorf(vertical ? view_x(a, 0) : view_y(0, a));
        draw_rect(vertical ? (Rect){ v, see.y0, v + 1, see.y1 } : (Rect){ see.x0, v, see.x1, v + 1 }, 0, k_);
    }
}

/* ---- the compositions, in a box from 0 to 1 ---- */

static Rect page;               /* its size as it is seen */
static double wide, high;       /* and in pixels of the picture */
static float strength = 1.6f;   /* of the lines */

static void line(float x0, float y0, float x1, float y1)
{
    double ax = x0 * wide, ay = y0 * high, bx = x1 * wide, by = y1 * high;
    draw_line(view_x(ax, ay), view_y(ax, ay), view_x(bx, by), view_y(bx, by), fmax2(1, ui_scale()), color(strength));
}

static void cross(float a, float b)
{
    const float at[2] = { a, b };
    for (int i = 0; i < 2; i++) { line(at[i], 0, at[i], 1); line(0, at[i], 1, at[i]); }
}

static void box(float m)
{
    line(m, m, 1 - m, m);
    line(1 - m, m, 1 - m, 1 - m);
    line(1 - m, 1 - m, m, 1 - m);
    line(m, 1 - m, m, m);
}

Rect grid_golden(float w, float h)
{
    bool up = h > w;
    float a = up ? h : w, b = up ? w : h;           /* the long side and the short one */
    if (a > b * PHI) a = b * PHI; else b = a / PHI;
    float gw = up ? b : a, gh = up ? a : b;
    return rect((w - gw) / 2, (h - gh) / 2, gw, gh);
}

void grid_spiral(int turn, int n, float (*xy)[2], float (*cut)[4])
{
    float x = 0, y = 0, w = PHI, h = 1;
    int per = (n - 1) / TURNS;
    for (int i = 0; i < n; i++) xy[i][0] = xy[i][1] = 0;
    for (int q = 0; q < TURNS; q++) {
        float s = q % 2 ? w : h, cx, cy;
        /* each time a square is taken from another side of what is left */
        switch (q % 4) {
        case 0: cx = x + s; cy = y + s; break;
        case 1: cx = x; cy = y + s; break;
        case 2: cx = x + w - s; cy = y; break;
        default: cx = x + w; cy = y + h - s;
        }
        for (int i = q ? 1 : 0; i <= per; i++) {
            float t = (float)i / (float)per * IRO_PI / 2, a = cosf(t) * s, b = sinf(t) * s;
            float px = cx + (q % 4 == 0 ? -a : q % 4 == 1 ? b : q % 4 == 2 ? a : -b);
            float py = cy + (q % 4 == 0 ? -b : q % 4 == 1 ? -a : q % 4 == 2 ? b : a);
            float *to = xy[q * per + i];
            to[0] = turn & 1 ? 1 - px / PHI : px / PHI;
            to[1] = turn & 2 ? 1 - py : py;
        }
        if (cut) {
            float at = q % 4 == 0 ? x + s : q % 4 == 1 ? y + s : q % 4 == 2 ? x + w - s : y + h - s;
            float l[4] = { q % 2 ? x : at, q % 2 ? at : y, q % 2 ? x + w : at, q % 2 ? at : y + h };
            for (int k = 0; k < 4; k++) {
                float v = k % 2 ? l[k] : l[k] / PHI;
                cut[q][k] = turn >> k % 2 & 1 ? 1 - v : v;
            }
        }
        switch (q % 4) {
        case 0: x += s; w -= s; break;
        case 1: y += s; h -= s; break;
        case 2: w -= s; break;
        default: h -= s;
        }
    }
}

/* A diagonal, and from the other two corners the lines that meet it squarely. */
static void triangles(void)
{
    float w = rect_w(page), h = rect_h(page), k = w * w / (w * w + h * h);
    bool other = assist.overlay_turn & 1;
#define L(x0, y0, x1, y1) line(other ? 1 - (x0) : (x0), y0, other ? 1 - (x1) : (x1), y1)
    L(0, 0, 1, 1);
    L(1, 0, k, k);
    L(0, 1, 1 - k, 1 - k);
#undef L
}

/* It is never stretched to the page: where the page is not golden, some of it is left out. */
static void spiral(void)
{
    float xy[TURNS * STEPS + 1][2], cut[TURNS][4], w = rect_w(page), h = rect_h(page);
    Rect g = grid_golden(w, h);
    int a = h > w;                      /* on a page higher than wide it stands */
    grid_spiral(assist.overlay_turn, COUNT(xy), xy, cut);
#define X(v) ((g.x0 + (v) * rect_w(g)) / w)
#define Y(v) ((g.y0 + (v) * rect_h(g)) / h)
    float was = strength;
    strength = .7f;                     /* the squares it comes from are only its reason */
    line(X(0), Y(0), X(1), Y(0));
    line(X(1), Y(0), X(1), Y(1));
    line(X(1), Y(1), X(0), Y(1));
    line(X(0), Y(1), X(0), Y(0));
    for (int i = 0; i < TURNS - 1; i++) line(X(cut[i][a]), Y(cut[i][!a]), X(cut[i][2 + a]), Y(cut[i][2 + !a]));
    strength = was;
    for (int i = 0; i + 1 < COUNT(xy); i++) line(X(xy[i][a]), Y(xy[i][!a]), X(xy[i + 1][a]), Y(xy[i + 1][!a]));
#undef X
#undef Y
}

static void overlay(int which)
{
    switch (which) {
    case OVER_THIRDS: cross(1 / 3.f, 2 / 3.f); break;
    case OVER_GOLDEN: cross(1 - 1 / PHI, 1 / PHI); break;
    case OVER_SPIRAL: spiral(); break;
    case OVER_DIAGONALS: line(0, 0, 1, 1); line(1, 0, 0, 1); break;
    case OVER_TRIANGLES: triangles(); break;
    case OVER_CENTER: line(.5f, 0, .5f, 1); line(0, .5f, 1, .5f); break;
    case OVER_SAFE: box(.05f); box(.1f); break;         /* what every screen shows, and where to write */
    }
}

void grid_draw(const Canvas *c)
{
    page = rect(view_x(0, 0), view_y(0, 0), (float)c->w * view_now.zoom * view_now.ax, (float)c->h * view_now.zoom);
    wide = c->w;
    high = c->h;
    Rect see = view_now.angle ? view_now.box : rect_and(page, view_now.box);
    if (rect_empty(see)) return;
    clip_push(see);
    if (assist.grid) { lines(c, true, see); lines(c, false, see); }
    for (int i = 0; i < OVERLAYS; i++) if (assist.overlay[i]) overlay(i);
    clip_pop();
}