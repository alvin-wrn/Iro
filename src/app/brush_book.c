#include "app/brush_book.h"
#include "app/config.h"
#include "core/json.h"
#include "platform/fs.h"

static SRWLOCK lock = SRWLOCK_INIT;     /* only programs read it from another thread */
static VEC(BrushSet) all;
static BrushSet last[2];
static bool loaded, had;

BrushSet brush_usual(bool erase)
{
    BrushSet b = { .size = erase ? 24 : 12, .opacity = 100, .flow = erase ? 100 : 60, .spacing = 12, .by_size = true, .nib = nib_ready(1) };
    for (int i = 0; i < SWAYS; i++) b.sway[i] = sway_usual(i);
    return b;
}

void brush_set(BrushSet *to, const BrushSet *from)
{
    Nib *was = to->nib;
    nib_ref(from->nib);
    *to = *from;
    nib_free(was);
}

void brush_leave(BrushSet *b) { nib_free(b->nib); b->nib = NULL; }

const Sway *brush_sway(const BrushSet *b)
{
    for (int i = 0; i < SWAYS; i++) if (!sway_idle(&b->sway[i])) return b->sway;
    return NULL;
}

/* ---- the file ---- */

static void write(JsonOut *w, const char *key, const BrushSet *b)
{
    const Nib *n = b->nib;
    jw_begin(w, key, '{');
    if (b->name[0]) jw_str(w, "name", b->name);
    jw_num(w, "size", b->size);
    jw_num(w, "opacity", b->opacity);
    jw_num(w, "flow", b->flow);
    jw_num(w, "spacing", b->spacing);
    jw_bool(w, "bySize", b->by_size);
    jw_bool(w, "byFlow", b->by_flow);
    if (n->form) {
        StrBuf d = { 0 };
        form_write(n->form, &d);
        jw_str(w, "path", d.n ? d.s : "");
        sb_free(&d);
        jw_num(w, "left", n->x0);
        jw_num(w, "top", n->y0);
        jw_num(w, "point", n->cell);
    }
    jw_num(w, "columns", n->w);
    jw_num(w, "rows", n->h);
    StrBuf s = { 0 };
    for (int i = 0; i < n->w * n->h; i++) sb_printf(&s, "%02x", n->at[i]);
    jw_str(w, "points", s.s);
    sb_free(&s);
    jw_begin(w, "changes", '{');
    for (int i = 0; i < SWAYS; i++) {
        const Sway *a = &b->sway[i];
        Sway usual = sway_usual(i);
        if (sway_idle(a) && a->n == 2 && a->cycle == usual.cycle && a->range == usual.range) continue;
        jw_begin(w, sway_ids[i], '{');
        jw_num(w, "cycle", a->cycle);
        jw_num(w, "range", a->range);
        jw_begin(w, "curve", '[');
        for (int k = 0; k < a->n; k++) { jw_num(w, NULL, a->at[k][0]); jw_num(w, NULL, a->at[k][1]); }
        jw_end(w, ']');
        jw_end(w, '}');
    }
    jw_end(w, '}');
    jw_end(w, '}');
}

/* The curves it says, and what was in its points over them; one from before 0.22 has only those. */
static Nib *shaped(const Json *j, Nib *points)
{
    const char *d = json_str(j, "path", "");
    Form *f = d[0] ? form_read(d) : NULL;
    if (f) {
        points->x0 = json_num(j, "left", -1);
        points->y0 = json_num(j, "top", -1);
        points->cell = fmax(0, json_num(j, "point", 0));
    }
    Nib *n = f ? nib_curved(f, points) : nib_traced(points);
    nib_free(points);
    return n;
}

static int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : 0; }
static double within(const Json *j, const char *key, double def, double lo, double hi) { double v = json_num(j, key, def); return v >= lo ? fmin(v, hi) : v < lo ? lo : def; }

/* Whatever the file says, what comes out can be painted with. */
static bool read(const Json *j, BrushSet *b)
{
    if (!j) return false;
    *b = brush_usual(false);
    str_copy(b->name, sizeof b->name, json_str(j, "name", ""));
    b->size = within(j, "size", b->size, .5, BRUSH_MOST);
    b->opacity = within(j, "opacity", 100, 1, 100);
    b->flow = within(j, "flow", 100, 1, 100);
    b->spacing = within(j, "spacing", 12, 1, 1000);
    b->by_size = json_bool(j, "bySize", true);
    b->by_flow = json_bool(j, "byFlow", false);
    const char *s = json_str(j, "points", "");
    int w = (int)within(j, "columns", 0, 0, NIB_MOST), h = (int)within(j, "rows", 0, 0, NIB_MOST);
    if (w && h && strlen(s) == (size_t)(w * h * 2)) {
        Nib *n = nib_new(w, h);
        for (int i = 0; i < w * h; i++) n->at[i] = (u8)(digit(s[i * 2]) * 16 + digit(s[i * 2 + 1]));
        nib_settle(n);
        nib_free(b->nib);
        b->nib = shaped(j, n);
    }
    const Json *c = json_get(j, "changes");
    for (int i = 0; i < SWAYS; i++) {
        const Json *a = json_get(c, sway_ids[i]), *curve = json_get(a, "curve");
        Sway *to = &b->sway[i];
        if (!a) continue;
        to->cycle = (float)within(a, "cycle", 16, .1, 1e6);
        to->range = (float)within(a, "range", to->range, .1, 1e5);
        float at[SWAY_POINTS * 2];
        int n = 0;
        json_each(k, curve) if (n < COUNT(at)) at[n++] = (float)fmin(1e5, fmax(-1e5, k->num));
        if (n < 4) continue;
        to->at[0][1] = at[1];
        to->at[1][1] = at[n / 2 * 2 - 1];
        for (int k = 1; k + 1 < n / 2; k++) sway_add(to, at[k * 2], at[k * 2 + 1]);
    }
    return true;
}

static void load(void)
{
    char path[600];
    size_t n;
    JsonDoc d;
    if (loaded) return;
    loaded = true;
    config_file("brushes.json", path, sizeof path);
    char *text = fs_read(path, &n);
    if (!text) return;
    if (json_parse(&d, text, n)) {
        json_each(j, json_get(d.root, "mine")) {
            BrushSet b;
            if (j->type != JSON_OBJ || !read(j, &b)) continue;
            if (b.name[0]) vec_push(&all, b); else brush_leave(&b);
        }
        had = read(json_get(d.root, "brush"), &last[0]);
        if (had && !read(json_get(d.root, "eraser"), &last[1])) last[1] = brush_usual(true);
        json_free(&d);
    }
    mem_free(text);
}

static void save(void)
{
    JsonOut w = { 0 };
    char path[600];
    jw_begin(&w, NULL, '{');
    if (had) { write(&w, "brush", &last[0]); write(&w, "eraser", &last[1]); }
    jw_begin(&w, "mine", '[');
    for (int i = 0; i < all.n; i++) write(&w, NULL, &all.v[i]);
    jw_end(&w, ']');
    jw_end(&w, '}');
    config_file("brushes.json", path, sizeof path);
    fs_write(path, w.sb.s, w.sb.n);
    sb_free(&w.sb);
}

/* ---- */

static void ready(void) { if (!loaded) { AcquireSRWLockExclusive(&lock); load(); ReleaseSRWLockExclusive(&lock); } }

int book_count(void) { ready(); return all.n; }
const BrushSet *book_at(int i) { return &all.v[i]; }

void book_keep(const char *name, const BrushSet *b)
{
    BrushSet m = { 0 };
    ready();
    brush_set(&m, b);
    str_copy(m.name, sizeof m.name, name);
    AcquireSRWLockExclusive(&lock);
    int i = 0;
    while (i < all.n && strcmp(all.v[i].name, m.name)) i++;
    if (i < all.n) { brush_leave(&all.v[i]); all.v[i] = m; } else vec_push(&all, m);
    save();
    ReleaseSRWLockExclusive(&lock);
}

void book_forget(int i)
{
    if (i < 0 || i >= all.n) return;
    AcquireSRWLockExclusive(&lock);
    brush_leave(&all.v[i]);
    vec_remove(&all, i);
    save();
    ReleaseSRWLockExclusive(&lock);
}

bool book_find(const char *name, BrushSet *out)
{
    ready();
    AcquireSRWLockShared(&lock);
    int i = 0;
    while (i < all.n && strcmp(all.v[i].name, name)) i++;
    bool found = i < all.n;
    if (found) { *out = (BrushSet){ 0 }; brush_set(out, &all.v[i]); }
    ReleaseSRWLockShared(&lock);
    return found;
}

bool book_last(BrushSet now[2])
{
    ready();
    for (int i = 0; had && i < 2; i++) brush_set(&now[i], &last[i]);
    return had;
}

void book_leave(const BrushSet now[2])
{
    ready();
    for (int i = 0; i < 2; i++) brush_set(&last[i], &now[i]);
    had = true;
    save();
}
