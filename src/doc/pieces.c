#include "doc/pieces.h"
#include "jobs/jobs.h"

#define BAND 64

static double area_of(const Path *p, int i)
{
    const Sub s = p->sub.v[i];
    const Pt *q = p->pt.v + s.first;
    double sum = 0;
    for (int k = 0; k < s.n; k++) { Pt a = q[k], b = q[(k + 1) % s.n]; sum += (double)a.x * b.y - (double)b.x * a.y; }
    return sum / 2;
}

/* A path with only that piece. */
static void alone(const Form *f, int loop, float tol, Path *p)
{
    Form one = *f;
    path_reset(p, tol);
    one.loop = f->loop + loop;
    one.loops = 1;
    form_outline(&one, p);
}

bool piece_adds(const Form *f, int loop)
{
    Path p = { 0 };
    alone(f, loop, .002f, &p);
    bool adds = area_of(&p, 0) >= 0;
    path_free(&p);
    return adds;
}

static void turn_around(Form *f, int loop)
{
    FormLoop l = f->loop[loop];
    FormNode *v = f->node + l.first;
    for (int i = 0; i < l.n; i++) {
        double was[2];
        memcpy(was, v[i].p[NODE_IN], sizeof was);
        memcpy(v[i].p[NODE_IN], v[i].p[NODE_OUT], sizeof was);
        memcpy(v[i].p[NODE_OUT], was, sizeof was);
    }
    for (int i = 1, k = l.n - 1; i < k; i++, k--) { FormNode n = v[i]; v[i] = v[k]; v[k] = n; }     /* the first one goes on being it */
}

void piece_set(Form *f, int loop, bool adds) { if (piece_adds(f, loop) != adds) turn_around(f, loop); }

void piece_drop(Form *f, int loop)
{
    u8 *gone = mem_alloc((size_t)f->nodes + 1);
    for (int i = 0; i < f->loop[loop].n; i++) gone[f->loop[loop].first + i] = 1;
    form_drop(f, gone);
    mem_free(gone);
}

void pieces_arrange(Form *f)
{
    Path p = { 0 };
    path_reset(&p, .002f);
    form_outline(f, &p);
    double *area = mem_alloc((size_t)(f->loops + 1) * sizeof *area);
    for (int i = 0; i < f->loops; i++) area[i] = area_of(&p, i);
    path_free(&p);
    /* the nodes stay where they are: only the order of the loops changes, and that is as good, since each one says where it begins */
    FormNode *node = mem_alloc((size_t)(f->nodes + 1) * sizeof *node);
    FormLoop *loop = mem_alloc((size_t)(f->loops + 1) * sizeof *loop);
    int n = 0, sign = 0;
    for (int i = 0; i < f->loops; i++) {
        int k = 0;
        for (int q = 1; q < f->loops; q++) if (fabs(area[q]) > fabs(area[k])) k = q;
        if (!sign) sign = area[k] < 0 ? -1 : 1;
        loop[i] = (FormLoop){ n, f->loop[k].n };
        memcpy(node + n, f->node + f->loop[k].first, (size_t)loop[i].n * sizeof *node);
        n += loop[i].n;
        area[k] = 0;
    }
    memcpy(f->node, node, (size_t)n * sizeof *node);
    memcpy(f->loop, loop, (size_t)f->loops * sizeof *loop);
    if (sign < 0) for (int i = 0; i < f->loops; i++) turn_around(f, i);
    mem_free(node);
    mem_free(loop);
    mem_free(area);
}

/* ---- ready to be looked at ---- */

typedef struct { bool adds; float box[4]; } About;
typedef struct { Path p; About *of; } Flat;

static Flat flatten(const Form *f, float tol)
{
    Flat o = { .of = mem_alloc((size_t)(f->loops + 1) * sizeof *o.of) };
    path_reset(&o.p, tol);
    form_outline(f, &o.p);
    for (int i = 0; i < f->loops; i++) {
        const Sub s = o.p.sub.v[i];
        About *a = &o.of[i];
        a->adds = area_of(&o.p, i) >= 0;
        a->box[0] = a->box[1] = 1e30f;
        a->box[2] = a->box[3] = -1e30f;
        for (int k = 0; k < s.n; k++) {
            Pt q = o.p.pt.v[s.first + k];
            a->box[0] = fmin2(a->box[0], q.x); a->box[1] = fmin2(a->box[1], q.y);
            a->box[2] = fmax2(a->box[2], q.x); a->box[3] = fmax2(a->box[3], q.y);
        }
    }
    return o;
}

static void leave(Flat *f) { path_free(&f->p); mem_free(f->of); }

typedef struct { const Flat *f; double k, dx, dy; Mask m; } Filling;

static void band(int part, void *user)
{
    const Filling *r = user;
    int y0 = part * BAND, h = imin(r->m.h, y0 + BAND) - y0;
    u8 *one = NULL;
    size_t room = 0;
    for (int i = 0; i < r->f->p.sub.n; i++) {
        const About *a = &r->f->of[i];
        int x0 = (int)fmax(0, floor(a->box[0] * r->k + r->dx)), x1 = (int)fmin(r->m.w, ceil(a->box[2] * r->k + r->dx) + 1);
        if (x0 >= x1 || a->box[3] * r->k + r->dy < y0 || a->box[1] * r->k + r->dy > y0 + h) continue;
        int w = x1 - x0;
        if ((size_t)w * (size_t)h > room) { mem_free(one); one = mem_alloc(room = (size_t)w * (size_t)h); }
        memset(one, 0, (size_t)w * (size_t)h);
        Path p = r->f->p;
        p.sub.v += i;
        p.sub.n = 1;
        raster_fill(&p, (float)r->k, (float)r->k, (float)(r->dx - x0), (float)(r->dy - y0), (Mask){ one, w, h, w });
        for (int y = 0; y < h; y++) {
            u8 *o = r->m.px + (size_t)(y + y0) * (size_t)r->m.stride + x0, *q = one + (size_t)y * (size_t)w;
            if (a->adds) { for (int x = 0; x < w; x++) if (q[x]) o[x] = (u8)(o[x] + ((255 - o[x]) * q[x] + 127) / 255); }
            else for (int x = 0; x < w; x++) if (q[x]) o[x] = (u8)(o[x] - (o[x] * q[x] + 127) / 255);
        }
    }
    mem_free(one);
}

void pieces_mask(const Form *f, double k, double dx, double dy, Mask m)
{
    Flat flat = flatten(f, (float)(.1 / k));
    jobs_for((m.h + BAND - 1) / BAND, band, &(Filling){ &flat, k, dx, dy, m });
    leave(&flat);
}

/* ---- its edge ---- */

static bool around(const Flat *f, int i, float x, float y)
{
    const float *b = f->of[i].box;
    if (x < b[0] || x > b[2] || y < b[1] || y > b[3]) return false;
    const Sub s = f->p.sub.v[i];
    const Pt *q = f->p.pt.v + s.first;
    int turns = 0;
    for (int k = 0; k < s.n; k++) {
        Pt u = q[k], v = q[k + 1 < s.n ? k + 1 : 0];
        if ((u.y <= y) == (v.y <= y)) continue;
        if ((v.x - u.x) * (y - u.y) / (v.y - u.y) + u.x > x) turns += v.y > u.y ? 1 : -1;
    }
    return turns != 0;
}

static bool inside(const Flat *f, float x, float y)
{
    bool in = false;
    for (int i = 0; i < f->p.sub.n; i++) if (in != f->of[i].adds && around(f, i, x, y)) in = f->of[i].adds;
    return in;
}

int piece_at(const Form *f, double x, double y)
{
    Flat flat = flatten(f, .002f);
    int i = f->loops - 1;
    while (i >= 0 && !around(&flat, i, (float)x, (float)y)) i--;
    leave(&flat);
    return i;
}

/* Is what is at one side of that place of the line not what is at the other? */
static bool shows(const Flat *f, Pt u, Pt v, float t, float nx, float ny)
{
    float x = u.x + (v.x - u.x) * t, y = u.y + (v.y - u.y) * t;
    return inside(f, x + nx, y + ny) != inside(f, x - nx, y - ny);
}

/* Between two places, one that is seen and one that is not, where that changes. */
static float turns(const Flat *f, Pt u, Pt v, float seen, float not_, float nx, float ny)
{
    for (int i = 0; i < 8; i++) { float t = (seen + not_) / 2; if (shows(f, u, v, t, nx, ny)) seen = t; else not_ = t; }
    return seen;
}

typedef void (*Seen)(const float s[4], void *user);

static void edges(const Form *f, float tol, Seen fn, void *user)
{
    Flat flat = flatten(f, tol);
    float size = 0;
    for (int i = 0; i < f->loops; i++) size = fmax2(size, fmax2(flat.of[i].box[2] - flat.of[i].box[0], flat.of[i].box[3] - flat.of[i].box[1]));
    for (int i = 0; i < f->loops; i++) {
        const Sub s = flat.p.sub.v[i];
        const Pt *q = flat.p.pt.v + s.first;
        const About *a = &flat.of[i];
        bool other = !a->adds;          /* does any other one come near it? */
        for (int k = 0; k < f->loops && !other; k++) {
            const float *b = flat.of[k].box;
            other = k != i && b[0] <= a->box[2] && b[2] >= a->box[0] && b[1] <= a->box[3] && b[3] >= a->box[1];
        }
        for (int k = 0; k < s.n; k++) {
            Pt u = q[k], v = q[(k + 1) % s.n];
            float l = hypotf(v.x - u.x, v.y - u.y);
            if (l <= 0) continue;
            int parts = other ? iclamp((int)ceilf(l / (size * .012f)), 1, 400) : 1;
            float nx = -(v.y - u.y) / l * size * 2e-4f, ny = (v.x - u.x) / l * size * 2e-4f;
            float from = 0;
            bool open = false;
            for (int j = 0; j <= parts; j++) {              /* those that go together are one */
                float t = ((float)j + .5f) / (float)parts, before = t - 1 / (float)parts;
                bool seen = j < parts && (!other || shows(&flat, u, v, t, nx, ny));
                if (seen && !open) { open = true; from = j ? turns(&flat, u, v, t, before, nx, ny) : 0; }
                if (seen || !open) continue;
                float to = j < parts ? turns(&flat, u, v, before, t, nx, ny) : 1;
                open = false;
                fn((const float[4]){ u.x + (v.x - u.x) * from, u.y + (v.y - u.y) * from, u.x + (v.x - u.x) * to, u.y + (v.y - u.y) * to }, user);
            }
        }
    }
    leave(&flat);
}

typedef struct { float (*to)[4]; int n, cap; } Writing;
static void write(const float s[4], void *user) { Writing *w = user; if (w->n < w->cap) memcpy(w->to[w->n], s, sizeof w->to[0]); w->n++; }

int pieces_edges(const Form *f, float tol, float (*to)[4], int cap)
{
    Writing w = { to, 0, cap };
    edges(f, tol, write, &w);
    return w.n;
}

typedef struct { VEC(Pt) v; } Ends;
static void ends(const float s[4], void *user) { Ends *e = user; vec_push(&e->v, ((Pt){ s[0], s[1] })); vec_push(&e->v, ((Pt){ s[2], s[3] })); }

bool pieces_box(const Form *f, double box[4], double *reach)
{
    Ends e = { 0 };
    edges(f, .0008f, ends, &e);
    box[0] = box[1] = 1e30;
    box[2] = box[3] = -1e30;
    *reach = 0;
    for (int i = 0; i < e.v.n; i++) {
        Pt q = e.v.v[i];
        box[0] = fmin(box[0], q.x); box[1] = fmin(box[1], q.y);
        box[2] = fmax(box[2], q.x); box[3] = fmax(box[3], q.y);
    }
    double cx = (box[0] + box[2]) / 2, cy = (box[1] + box[3]) / 2;
    for (int i = 0; i < e.v.n; i++) *reach = fmax(*reach, hypot(e.v.v[i].x - cx, e.v.v[i].y - cy));
    bool any = e.v.n && box[2] - box[0] > 1e-6 && box[3] - box[1] > 1e-6;
    vec_free(&e.v);
    if (any) return true;
    memset(box, 0, 4 * sizeof *box);
    *reach = 0;
    return false;
}
