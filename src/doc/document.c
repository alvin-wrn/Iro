#include "doc/document.h"
#include "core/str.h"
#include "doc/ink.h"

/* ---- pixels ---- */

Block *block_new(void)
{
    Block *b = calloc(1, sizeof *b);
    if (b) b->refs = 1;
    return b;
}

Block *block_copy(const Block *from)
{
    Block *b = malloc(sizeof *b);
    if (!b) return NULL;
    b->refs = 1;
    memcpy(b->px, from->px, sizeof b->px);
    return b;
}

Block *block_ref(Block *b) { if (b) InterlockedIncrement(&b->refs); return b; }
void block_free(Block *b) { if (b && !InterlockedDecrement(&b->refs)) free(b); }

void thumb_size(int w, int h, int *tw, int *th)
{
    *tw = w >= h ? THUMB : imax(1, (int)((double)w * THUMB / h + .5));
    *th = h >= w ? THUMB : imax(1, (int)((double)h * THUMB / w + .5));
}

/* Counting goes on from one to the next, so that two never look like the same. */
void thumb_init(Thumb *t)
{
    static volatile LONG next = 1;
    InitializeSRWLock(&t->lock);
    t->rev = InterlockedAdd(&next, 1 << 16);
    t->made = t->rev - 1;
}

Store *store_new(int x0, int y0, int w, int h)
{
    Store *s = mem_alloc(sizeof *s);
    s->refs = 1;
    s->x0 = x0;
    s->y0 = y0;
    s->w = w;
    s->h = h;
    s->at = mem_alloc((size_t)w * (size_t)h * sizeof *s->at);
    thumb_init(&s->thumb);
    return s;
}

Store *store_copy(const Store *s)
{
    Store *n = store_new(s->x0, s->y0, s->w, s->h);
    for (int i = 0; i < s->w * s->h; i++) n->at[i] = block_ref(s->at[i]);
    if (s->under) n->under = store_copy(s->under);
    n->how = s->how;
    n->ink = ink_ref(s->ink);
    return n;
}

Store *store_ref(Store *s) { InterlockedIncrement(&s->refs); return s; }

void store_free(Store *s)
{
    if (!s || InterlockedDecrement(&s->refs)) return;
    store_free(s->under);
    ink_free(s->ink);
    for (int i = 0; i < s->w * s->h; i++) block_free(s->at[i]);
    mem_free(s->at);
    mem_free(s);
}

u64 store_bytes(const Store *s)
{
    u64 n = s->under ? store_bytes(s->under) : 0;
    for (int i = 0; i < s->w * s->h; i++) n += s->at[i] ? sizeof(Block) : 0;
    return n;
}

static int down(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

Store *store_shift(const Store *s, int dx, int dy, int tw, int th)
{
    int qx = down(dx, TILE), qy = down(dy, TILE), rx = dx - qx * TILE, ry = dy - qy * TILE;
    /* what is empty at the sides is left behind, so that moving back and forth does not grow it */
    int ux0 = 1 << 30, uy0 = 1 << 30, ux1 = -(1 << 30), uy1 = -(1 << 30);
    for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w; x++)
        if (s->at[y * s->w + x]) {
            ux0 = imin(ux0, s->x0 + x); ux1 = imax(ux1, s->x0 + x + 1);
            uy0 = imin(uy0, s->y0 + y); uy1 = imax(uy1, s->y0 + y + 1);
        }
    int x0 = 0, y0 = 0, x1 = tw, y1 = th;
    if (ux1 > ux0) {
        x0 = imin(0, ux0 + qx); y0 = imin(0, uy0 + qy);
        x1 = imax(tw, ux1 + qx + (rx != 0)); y1 = imax(th, uy1 + qy + (ry != 0));
    }
    Store *n = store_new(x0, y0, x1 - x0, y1 - y0);
    if (s->under) n->under = store_shift(s->under, dx, dy, tw, th);
    n->how = s->how;
    if (s->ink) n->ink = ink_move(ink_ref(s->ink), (const double[9]){ 1, 0, dx, 0, 1, dy });
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            Block *b = s->at[y * s->w + x];
            if (!b) continue;
            for (int k = 0; k < 4; k++) {
                int px = k & 1, py = k >> 1;
                if ((px && !rx) || (py && !ry)) continue;
                int i = store_index(n, s->x0 + x + qx + px, s->y0 + y + qy + py);
                if (!rx && !ry) { n->at[i] = block_ref(b); continue; }
                int fx = px ? TILE - rx : 0, fy = py ? TILE - ry : 0, tx = px ? 0 : rx, ty = py ? 0 : ry;
                int w = px ? rx : TILE - rx, h = py ? ry : TILE - ry;
                bool any = false;
                for (int j = 0; j < h && !any; j++) for (int q = 0; q < w && !any; q++) any = b->px[(fy + j) * TILE + fx + q] != 0;
                if (!any || (!n->at[i] && !(n->at[i] = block_new()))) continue;
                for (int j = 0; j < h; j++) memcpy(n->at[i]->px + (ty + j) * TILE + tx, b->px + (fy + j) * TILE + fx, (size_t)w * sizeof(u32));
            }
        }
    return n;
}

bool store_bounds(const Store *s, int box[4])
{
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (int ty = 0; ty < s->h; ty++)
        for (int tx = 0; tx < s->w; tx++) {
            const Block *b = s->at[ty * s->w + tx];
            if (!b) continue;
            int ox = (s->x0 + tx) * TILE, oy = (s->y0 + ty) * TILE;
            if (ox >= x0 && oy >= y0 && ox + TILE <= x1 && oy + TILE <= y1) continue;
            for (int y = 0; y < TILE; y++) {
                const u32 *p = b->px + y * TILE;
                int l = 0, r = TILE;
                while (l < TILE && !(p[l] >> 24)) l++;
                if (l == TILE) continue;
                while (!(p[r - 1] >> 24)) r--;
                x0 = imin(x0, ox + l); x1 = imax(x1, ox + r);
                y0 = imin(y0, oy + y); y1 = imax(y1, oy + y + 1);
            }
        }
    int more[4];
    if (s->under && store_bounds(s->under, more)) { x0 = imin(x0, more[0]); y0 = imin(y0, more[1]); x1 = imax(x1, more[2]); y1 = imax(y1, more[3]); }
    box[0] = x0; box[1] = y0; box[2] = x1; box[3] = y1;
    return x1 > x0;
}

Store *store_flat(const Store *s)
{
    if (!s->under) return store_copy(s);
    Store *low = store_flat(s->under);
    int x0 = imin(s->x0, low->x0), y0 = imin(s->y0, low->y0), x1 = imax(s->x0 + s->w, low->x0 + low->w), y1 = imax(s->y0 + s->h, low->y0 + low->h);
    Store *n = store_new(x0, y0, x1 - x0, y1 - y0);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        Block *a = store_get(s, x, y), *b = store_get(low, x, y), **o = &n->at[store_index(n, x, y)];
        if (!a || !b) { *o = block_ref(a ? a : b); continue; }
        if ((*o = block_copy(b)) != NULL) blend_row((*o)->px, a->px, TILE * TILE, BLEND_NORMAL, 255);
    }
    store_free(low);
    return n;
}

Surface *surface_new(int n)
{
    Surface *s = mem_alloc(sizeof *s);
    s->refs = 1;
    s->n = n;
    s->tiles = mem_alloc((size_t)n * sizeof *s->tiles);
    for (int i = 0; i < n; i++) { InitializeSRWLock(&s->tiles[i].lock); s->tiles[i].rev = 1; }
    thumb_init(&s->thumb);
    return s;
}

Surface *surface_ref(Surface *s) { InterlockedIncrement(&s->refs); return s; }

void surface_free(Surface *s)
{
    if (!s || InterlockedDecrement(&s->refs)) return;
    for (int i = 0; i < s->n; i++) { free(s->tiles[i].px); free(s->tiles[i].under); free(s->tiles[i].over); }
    mem_free(s->tiles);
    mem_free(s);
}

void tile_make_levels(u32 *px, const int box[4])
{
    int x0 = box[0], y0 = box[1], x1 = box[2], y1 = box[3];
    for (int n = TILE; n > 1; n /= 2) {
        u32 *to = px + n * n;
        x0 /= 2; y0 /= 2;
        x1 = (x1 + 1) / 2; y1 = (y1 + 1) / 2;
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                const u32 *a = px + (y * 2) * n + x * 2, *b = a + n;
                u32 rb = (a[0] & 0xFF00FF) + (a[1] & 0xFF00FF) + (b[0] & 0xFF00FF) + (b[1] & 0xFF00FF) + 0x20002;
                u32 ag = (a[0] >> 8 & 0xFF00FF) + (a[1] >> 8 & 0xFF00FF) + (b[0] >> 8 & 0xFF00FF) + (b[1] >> 8 & 0xFF00FF) + 0x20002;
                to[y * (n / 2) + x] = (rb >> 2 & 0xFF00FF) | (ag << 6 & 0xFF00FF00);
            }
        px = to;
    }
}

/* ---- the project ---- */

u32 doc_new_id(void)
{
    static volatile LONG next;
    return (u32)InterlockedIncrement(&next);
}

Canvas *canvas_make(const char *name, int w, int h, u32 paper, const char *layer)
{
    Canvas *c = mem_alloc(sizeof *c);
    c->refs = 1;
    c->id = doc_new_id();
    str_copy(c->name, sizeof c->name, name);
    c->w = w;
    c->h = h;
    c->tw = (w + TILE - 1) / TILE;
    c->th = (h + TILE - 1) / TILE;
    c->paper = paper;
    c->surface = surface_new(c->tw * c->th);
    if (layer) {
        Layer l = { .id = doc_new_id(), .store = store_new(0, 0, c->tw, c->th), .opacity = 100 };
        str_copy(l.name, sizeof l.name, layer);
        vec_push(&c->layer, l);
        nest_arrange(c);
    }
    return c;
}

void layer_hold(const Layer *l)
{
    store_ref(l->store);
    if (l->shown) store_ref(l->shown);
    origin_ref(l->origin);
    effects_ref(l->fx);
    cover_ref(l->mask);
    if (l->made.store) store_ref(l->made.store);
    cover_ref(l->made.mask);
}

void layer_leave(Layer *l)
{
    store_free(l->store);
    store_free(l->shown);
    origin_free(l->origin);
    effects_free(l->fx);
    cover_free(l->mask);
    store_free(l->made.store);
    cover_free(l->made.mask);
}

bool canvas_follows(const Canvas *c, u32 layer, u32 other)
{
    for (int turns = 0; turns <= c->layer.n; turns++) {
        int i = canvas_find_layer(c, layer);
        const Layer *l = i < 0 ? NULL : &c->layer.v[i];
        layer = !l ? 0 : l->follow ? l->follow : l->live.of;
        if (!layer || layer == other) return layer != 0;
    }
    return false;
}

Canvas *canvas_ref(Canvas *c) { InterlockedIncrement(&c->refs); return c; }

void canvas_free(Canvas *c)
{
    if (!c || InterlockedDecrement(&c->refs)) return;
    for (int i = 0; i < c->layer.n; i++) layer_leave(&c->layer.v[i]);
    vec_free(&c->layer);
    for (int i = 0; i < c->guide.n; i++) guide_leave(&c->guide.v[i]);
    vec_free(&c->guide);
    vec_free(&c->relation);
    vec_free(&c->group);
    vec_free(&c->tree);
    cover_free(c->selected);
    surface_free(c->surface);
    mem_free(c);
}

Canvas *canvas_copy(const Canvas *c)
{
    Canvas *n = mem_alloc(sizeof *n);
    *n = *c;
    n->refs = 1;
    memset(&n->layer, 0, sizeof n->layer);
    memset(&n->guide, 0, sizeof n->guide);
    memset(&n->relation, 0, sizeof n->relation);
    memset(&n->group, 0, sizeof n->group);
    memset(&n->tree, 0, sizeof n->tree);
    vec_reserve(&n->layer, c->layer.n + 1);
    for (int i = 0; i < c->layer.n; i++) { vec_push(&n->layer, c->layer.v[i]); layer_hold(&c->layer.v[i]); }
    for (int i = 0; i < c->guide.n; i++) guide_hold(&c->guide.v[i]);
#define SAME(of) do { if (c->of.n) { vec_reserve(&n->of, c->of.n + 1); memcpy(n->of.v, c->of.v, (size_t)c->of.n * sizeof *c->of.v); n->of.n = c->of.n; } } while (0)
    SAME(guide);
    SAME(relation);
    SAME(group);
    SAME(tree);
#undef SAME
    surface_ref(n->surface);
    cover_ref(n->selected);
    return n;
}

Project *project_new(const char *name, ColorMode mode, Print print, double dpi, Unit unit)
{
    Project *p = mem_alloc(sizeof *p);
    p->refs = 1;
    p->id = doc_new_id();
    str_copy(p->name, sizeof p->name, name);
    p->mode = mode;
    p->print = print;
    p->dpi = dpi;
    p->aspect = 1;
    p->unit = unit;
    return p;
}

Project *project_ref(Project *p) { InterlockedIncrement(&p->refs); return p; }

void project_free(Project *p)
{
    if (!p || InterlockedDecrement(&p->refs)) return;
    for (int i = 0; i < p->canvas.n; i++) canvas_free(p->canvas.v[i]);
    vec_free(&p->canvas);
    vec_free(&p->res);
    rules_free(p->rules);
    mem_free(p);
}

Project *project_copy(const Project *p)
{
    Project *n = mem_alloc(sizeof *n);
    *n = *p;
    n->refs = 1;
    memset(&n->canvas, 0, sizeof n->canvas);
    memset(&n->res, 0, sizeof n->res);
    rules_ref(n->rules);
    if (p->res.n) { vec_reserve(&n->res, p->res.n); memcpy(n->res.v, p->res.v, (size_t)p->res.n * sizeof *p->res.v); n->res.n = p->res.n; }
    for (int i = 0; i < p->canvas.n; i++) vec_push(&n->canvas, canvas_ref(p->canvas.v[i]));
    return n;
}

const char *const media_ids[MEDIA_COUNT] = { "link", "folder", "pack" };
const char *const resource_folders[RES_KINDS] = { "fonts", "images", "files" };

ResourceKind resource_kind(const char *name)
{
    static const char *const ends[2] = { " ttf otf ttc otc woff woff2 ", " png jpg jpeg tif tiff bmp gif webp svg psd exr hdr avif heic " };
    const char *dot = strrchr(name, '.');
    char s[16];
    if (!dot || strlen(dot) > 8) return RES_FILE;
    snprintf(s, sizeof s, " %s ", dot + 1);
    for (char *p = s; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
    for (int i = 0; i < 2; i++) if (strstr(ends[i], s)) return (ResourceKind)i;
    return RES_FILE;
}

void project_add_resource(Project *p, const char *path, const char *name)
{
    Resource r = { 0 };
    if (!name) {
        name = path;
        for (const char *s = path; *s; s++) if (*s == '\\' || *s == '/') name = s + 1;
    }
    str_copy(r.path, sizeof r.path, path);
    str_copy(r.name, sizeof r.name, name);
    r.kind = resource_kind(name);
    const char *dot = strrchr(name, '.');
    int stem = dot ? (int)(dot - name) : (int)strlen(name);
    for (int n = 2;; n++) {
        bool used = false;
        for (int i = 0; i < p->res.n; i++) used |= !_stricmp(p->res.v[i].name, r.name);
        if (!used) break;
        snprintf(r.name, sizeof r.name, "%.*s %d%s", imin(stem, 100), name, n, dot ? dot : "");
    }
    vec_push(&p->res, r);
}

void project_add(Project *p, Canvas *c, int at)
{
    at = iclamp(at, 0, p->canvas.n);
    vec_insert(&p->canvas, at, c);
}

Canvas *project_edit(Project *p, int i)
{
    Canvas *old = p->canvas.v[i];
    p->canvas.v[i] = canvas_copy(old);
    canvas_free(old);
    return p->canvas.v[i];
}

int project_find(const Project *p, u32 id)
{
    for (int i = 0; i < p->canvas.n; i++) if (p->canvas.v[i]->id == id) return i;
    return -1;
}

int canvas_find_layer(const Canvas *c, u32 id)
{
    for (int i = 0; i < c->layer.n; i++) if (c->layer.v[i].id == id) return i;
    return -1;
}

void canvas_remove_layer(Canvas *c, int i)
{
    u32 id = c->layer.v[i].id;
    layer_leave(&c->layer.v[i]);
    vec_remove(&c->layer, i);
    for (int k = 0; k < c->layer.n; k++) {
        if (c->layer.v[k].follow == id) c->layer.v[k].follow = 0;
        if (c->layer.v[k].live.of == id) c->layer.v[k].live.of = 0;     /* what it shows stays, and is its own */
    }
    for (int k = 0; k < c->guide.n; k++) if (c->guide.v[k].layer == id) c->guide.v[k].layer = 0;
    for (int k = c->relation.n - 1; k >= 0; k--) if (relation_has(&c->relation.v[k], END_LAYER, id)) vec_remove(&c->relation, k);
    if (c->active > i || c->active >= c->layer.n) c->active = imax(0, c->active - 1);
}

int canvas_find_guide(const Canvas *c, u32 id)
{
    for (int i = 0; i < c->guide.n; i++) if (c->guide.v[i].id == id) return i;
    return -1;
}

void canvas_remove_guide(Canvas *c, int i)
{
    u32 id = c->guide.v[i].id;
    guide_leave(&c->guide.v[i]);
    vec_remove(&c->guide, i);
    for (int k = c->relation.n - 1; k >= 0; k--) if (relation_has(&c->relation.v[k], END_GUIDE, id)) vec_remove(&c->relation, k);
}

Project *project_freeze(const Project *p)
{
    Project *n = project_copy(p);
    for (int i = 0; i < n->canvas.n; i++) {
        Canvas *c = project_edit(n, i);
        for (int k = 0; k < c->layer.n; k++) {
            Store *own = store_copy(c->layer.v[k].store);
            store_free(c->layer.v[k].store);
            c->layer.v[k].store = own;
            if (c->layer.v[k].mask) { Cover *m = cover_copy(c->layer.v[k].mask); cover_free(c->layer.v[k].mask); c->layer.v[k].mask = m; }
            if (!c->layer.v[k].shown) continue;
            own = store_copy(c->layer.v[k].shown);
            store_free(c->layer.v[k].shown);
            c->layer.v[k].shown = own;
        }
        for (int k = 0; k < c->layer.n; k++) {          /* those that show others are up to date, but of the copies */
            Layer *l = &c->layer.v[k];
            int of = l->live.of ? canvas_find_layer(c, l->live.of) : -1;
            if (of < 0) continue;
            store_free(l->made.store);
            cover_free(l->made.mask);
            l->made.store = store_ref(c->layer.v[of].store);
            l->made.mask = cover_ref(c->layer.v[of].mask);
        }
    }
    return n;
}

static Project *current;

const Project *project_current(void) { return current; }
void project_set_current(Project *p) { Project *old = current; current = p; project_free(old); }
const Canvas *project_canvas(void) { return current ? current->canvas.v[current->active] : NULL; }
