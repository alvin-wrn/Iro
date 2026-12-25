#include "canvas/follow.h"

#define AWAY 3.                         /* reaches: further than this it is let go */
#define EASE 4.                         /* and what it takes to make up for the change */
#define ALONG .9                        /* how much of what the hand moves has to be along the guide */

static struct {
    bool began;
    u32 held;                           /* the guide, or 0 */
    int at;
    double x, y, p;                     /* the hand */
    double ax, ay;                      /* it was here when it was last looked whether it goes along something */
    double ox, oy;                      /* what was put */
    double qx, qy;                      /* and where it was on the guide */
    double dx, dy, gone;                /* what is left to make up, when it changed, and the way since then */
} now;

void follow_begin(void) { memset(&now, 0, sizeof now); now.at = -1; }
int follow_guide(void) { return now.held ? now.at : -1; }

static int nearest(const Canvas *c, double aspect, double reach, double x, double y, double *px, double *py)
{
    int found = -1;
    for (int i = 0; i < c->guide.n; i++) {
        double qx, qy, d;
        if (guide_unseen(&c->guide.v[i]) || (d = guide_closest(&c->guide.v[i], aspect, x, y, &qx, &qy)) >= reach) continue;
        reach = d;
        found = i;
        *px = qx;
        *py = qy;
    }
    return found;
}

bool follow_near(const Canvas *c, double aspect, double reach, double x, double y, double *px, double *py) { return nearest(c, aspect, reach, x, y, px, py) >= 0; }

static double far_(double aspect, double x0, double y0, double x1, double y1) { return hypot((x1 - x0) * aspect, y1 - y0); }

/* From here on it goes to another place: what is between them is made up. */
static void change(u32 held, int at, double tx, double ty)
{
    now.held = held;
    now.at = at;
    now.dx = now.ox - tx;
    now.dy = now.oy - ty;
    now.gone = 0;
}

/* Is there one here that goes where the hand does? */
static void look(const Canvas *c, double aspect, double reach, double x, double y)
{
    double way = far_(aspect, now.ax, now.ay, x, y), qx, qy, wx, wy;
    if (way < reach / 3) return;
    int i = nearest(c, aspect, reach, x, y, &qx, &qy);
    if (i >= 0 && c->guide.v[i].id != now.held && guide_closest(&c->guide.v[i], aspect, now.ax, now.ay, &wx, &wy) < reach * 1.5 && far_(aspect, wx, wy, qx, qy) > way * ALONG) {
        guide_closest(&c->guide.v[i], aspect, now.x, now.y, &qx, &qy);
        change(c->guide.v[i].id, i, qx, qy);
        now.qx = qx;
        now.qy = qy;
    }
    now.ax = x;
    now.ay = y;
}

void follow_to(const Canvas *c, double aspect, double reach, double step, float x, float y, float pressure, bool free, FollowPut put)
{
    double qx = x, qy = y;
    if (now.held && ((now.at = canvas_find_guide(c, now.held)) < 0 || guide_unseen(&c->guide.v[now.at]))) change(0, -1, now.x, now.y);
    if (!now.began) {
        int i = free ? -1 : nearest(c, aspect, reach, x, y, &qx, &qy);
        now.began = true;
        now.held = i < 0 ? 0 : c->guide.v[i].id;
        now.at = i;
        now.x = now.ax = x;
        now.y = now.ay = y;
        now.p = pressure;
        now.ox = now.qx = qx;
        now.oy = now.qy = qy;
        now.gone = 1e9;
        put((float)qx, (float)qy, pressure);
        return;
    }
    if (free && now.held) change(0, -1, now.x, now.y);
    if (!free) {
        /* one that holds it has the word until the hand leaves it; then any other that is there */
        double d = now.held ? guide_closest(&c->guide.v[now.at], aspect, x, y, &qx, &qy) : 1e9;
        if (d > reach) look(c, aspect, reach, x, y);
    }
    double fx = now.x, fy = now.y, fp = now.p, way = far_(aspect, fx, fy, x, y);
    bool plain = !now.held && now.gone >= EASE * reach;
    int n = plain ? 1 : (int)fmin(4096, fmax(1, ceil(way / step)));
    for (int i = 1; i <= n; i++) {
        double t = (double)i / n, hx = fx + (x - fx) * t, hy = fy + (y - fy) * t, tx = hx, ty = hy;
        if (now.held) {
            if (guide_closest(&c->guide.v[now.at], aspect, hx, hy, &tx, &ty) > AWAY * reach) { tx = hx; ty = hy; change(0, -1, hx, hy); }
            else {
                /* another part of the same guide came nearer */
                if (far_(aspect, now.qx, now.qy, tx, ty) > 6 * way / n + reach) change(now.held, now.at, tx, ty);
                now.qx = tx;
                now.qy = ty;
            }
        }
        now.gone += way / n;
        double u = fmin(1, now.gone / (EASE * reach)), left = 1 - u * u * (3 - 2 * u);
        now.ox = tx + now.dx * left;
        now.oy = ty + now.dy * left;
        now.x = hx;
        now.y = hy;
        put((float)now.ox, (float)now.oy, (float)(fp + (pressure - fp) * t));
    }
    now.x = x;
    now.y = y;
    now.p = pressure;
}
