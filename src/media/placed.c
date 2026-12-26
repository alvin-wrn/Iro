#include "core/str.h"
#include "doc/transform.h"
#include "files/picture.h"
#include "files/resources.h"
#include "jobs/jobs.h"
#include "media/media.h"

/* ---- from rows to blocks ---- */

typedef struct { const u32 *px; int w, h; Store *to; } Cut;

static void cut(int i, void *ctx)
{
    const Cut *c = ctx;
    int x0 = i % c->to->w * TILE, y0 = i / c->to->w * TILE, w = imin(TILE, c->w - x0), h = imin(TILE, c->h - y0);
    bool any = false;
    for (int y = 0; y < h && !any; y++) for (int x = 0; x < w && !any; x++) any = c->px[(size_t)(y0 + y) * (size_t)c->w + (size_t)(x0 + x)] != 0;
    Block *b = any ? block_new() : NULL;
    if (!b) return;
    for (int y = 0; y < h; y++) memcpy(b->px + y * TILE, c->px + (size_t)(y0 + y) * (size_t)c->w + x0, (size_t)w * 4);
    c->to->at[i] = b;
}

Store *placed_from(const u32 *px, int w, int h)
{
    Cut c = { px, w, h, store_new(0, 0, (w + TILE - 1) / TILE, (h + TILE - 1) / TILE) };
    jobs_for(c.to->w * c.to->h, cut, &c);
    return c.to;
}

/* ---- the last one ---- */

static SRWLOCK lock = SRWLOCK_INIT;
static struct { char where[520]; Store *s; int w, h; double dpi; } last;

void placed_forget(void)
{
    AcquireSRWLockExclusive(&lock);
    store_free(last.s);
    memset(&last, 0, sizeof last);
    ReleaseSRWLockExclusive(&lock);
}

static Store *get(const char *where, int *w, int *h, double *dpi, const char **why)
{
    AcquireSRWLockExclusive(&lock);         /* whoever comes meanwhile wants the same one */
    if (!last.s || _stricmp(last.where, where)) {
        Picture p;
        store_free(last.s);
        memset(&last, 0, sizeof last);
        if (picture_read_file(where, &p, why)) {
            str_copy(last.where, sizeof last.where, where);
            last.s = placed_from(p.px, p.w, p.h);
            last.w = p.w;
            last.h = p.h;
            last.dpi = p.dpi;
            picture_free(&p);
        }
    }
    Store *s = last.s ? store_ref(last.s) : NULL;
    *w = last.w;
    *h = last.h;
    *dpi = last.dpi;
    ReleaseSRWLockExclusive(&lock);
    return s;
}

bool placed_load(const char *where, int *w, int *h, double *dpi, const char **why)
{
    Store *s = get(where, w, h, dpi, why);
    store_free(s);
    return s != NULL;
}

Store *placed_draw(const char *where, const Origin *o, int tw, int th)
{
    int w, h;
    double dpi;
    const char *why;
    Store *s = get(where, &w, &h, &dpi, &why), *to;
    if (!s) return NULL;
    const double *m = o->m;
    if (w != o->w || h != o->h) { store_free(s); return NULL; }     /* the file is another one now */
    if (!affine_bends(m) && m[0] == 1 && m[4] == 1 && !m[1] && !m[3] && m[2] == floor(m[2]) && m[5] == floor(m[5])) to = store_shift(s, (int)m[2], (int)m[5], tw, th);
    else {
        Affine a;
        memcpy(a.m, m, sizeof a.m);
        to = store_affine(s, &a, true, tw, th);
    }
    store_free(s);
    return to;
}

Store *media_draw(const Project *p, const Origin *o, int tw, int th)
{
    if (o->kind == ORIGIN_TEXT) return letters_draw(p, o, tw, th);
    if (o->kind == ORIGIN_SHAPE) return shapes_draw(o, tw, th, NULL);
    char where[520];
    for (int i = 0; i < p->res.n; i++) {
        if (strcmp(p->res.v[i].name, o->res)) continue;
        resource_where(p, &p->res.v[i], where, sizeof where);
        return placed_draw(where, o, tw, th);
    }
    return NULL;
}
