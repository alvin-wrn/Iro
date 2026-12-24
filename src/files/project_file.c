#include "files/project_file.h"
#include "core/deflate.h"
#include "core/json.h"
#include "jobs/jobs.h"
#include "platform/fs.h"

/* The head, the blocks one after another, the table of blocks, the index in JSON
   and a tail that says where those two are. */
#define HEAD "IROPROJ\n"
#define TAIL "IROEND\r\n"
#define VERSION 1

typedef struct { i32 tx, ty; u64 at; u32 size, crc; } Entry;
typedef struct { u64 table, index; u32 entries, index_size, index_crc, version; char mark[8]; } Tail;

/* Each channel by itself, and each pixel as what it differs from the one before:
   that is what repeats in a drawing. */
static void take_apart(const u32 *px, u8 *out)
{
    for (int k = 0; k < 4; k++)
        for (int y = 0; y < TILE; y++) {
            u8 last = 0;
            for (int x = 0; x < TILE; x++) { u8 v = (u8)(px[y * TILE + x] >> 8 * k); *out++ = (u8)(v - last); last = v; }
        }
}

static void put_together(const u8 *in, u32 *px)
{
    for (int k = 0; k < 4; k++)
        for (int y = 0; y < TILE; y++) {
            u8 v = 0;
            for (int x = 0; x < TILE; x++) px[y * TILE + x] |= (u32)(v = (u8)(v + *in++)) << 8 * k;
        }
}

/* ---- saving ---- */

typedef struct { const Block *b; Entry e; StrBuf out; } Piece;

static void pack(int i, void *ctx)
{
    Piece *p = (Piece *)ctx + i;
    u8 *raw = mem_alloc(TILE * TILE * 4);
    take_apart(p->b->px, raw);
    deflate_piece(&p->out, raw, TILE * TILE * 4, true);
    p->e.size = (u32)p->out.n;
    p->e.crc = crc32_add(0, p->out.s, p->out.n);
    mem_free(raw);
}

static bool blank(const Block *b)
{
    for (int i = 0; i < TILE * TILE; i++) if (b->px[i]) return false;
    return true;
}

static void hex(JsonOut *w, const char *key, u32 c)
{
    char s[16];
    snprintf(s, sizeof s, "#%06X", c & 0xFFFFFF);
    jw_str(w, key, s);
}

static void index_canvas(JsonOut *w, const Canvas *c, int *first, const int *counts)
{
    jw_begin(w, NULL, '{');
    jw_str(w, "name", c->name);
    jw_num(w, "width", c->w);
    jw_num(w, "height", c->h);
    if (c->paper) hex(w, "background", c->paper);
    jw_num(w, "activeLayer", c->active);
    jw_begin(w, "guides", '[');
    for (int i = 0; i < c->guide.n; i++) {
        jw_begin(w, NULL, '{');
        jw_bool(w, "vertical", c->guide.v[i].vertical);
        jw_num(w, "at", c->guide.v[i].at);
        jw_end(w, '}');
    }
    jw_end(w, ']');
    jw_begin(w, "layers", '[');
    for (int i = 0; i < c->layer.n; i++) {
        const Layer *l = &c->layer.v[i];
        jw_begin(w, NULL, '{');
        jw_str(w, "name", l->name);
        jw_str(w, "blend", blend_ids[l->blend]);
        jw_num(w, "opacity", l->opacity);
        jw_bool(w, "hidden", l->hidden);
        jw_bool(w, "locked", l->locked);
        jw_bool(w, "keepAlpha", l->keep_alpha);
        jw_num(w, "firstBlock", *first);
        jw_num(w, "blocks", counts[i]);
        *first += counts[i];
        jw_end(w, '}');
    }
    jw_end(w, ']');
    jw_end(w, '}');
}

bool project_save(const Project *p, const char *path)
{
    FsOut *f = fs_out_open(path);
    if (!f) return false;
    VEC(Entry) table = { 0 };
    VEC(int) counts = { 0 };
    int batch = jobs_workers() * 4 + 4, n = 0;
    Piece *piece = mem_alloc((size_t)batch * sizeof *piece);
    fs_out_add(f, HEAD, 8);
    for (int ci = 0; ci < p->canvas.n; ci++)
        for (int li = 0; li < p->canvas.v[ci]->layer.n; li++) {
            const Store *s = p->canvas.v[ci]->layer.v[li].store;
            int before = table.n;
            for (int i = 0; i <= s->w * s->h; i++) {
                bool end = i == s->w * s->h;
                if (!end && s->at[i] && !blank(s->at[i])) {
                    piece[n].b = s->at[i];
                    piece[n++].e = (Entry){ .tx = s->x0 + i % s->w, .ty = s->y0 + i / s->w };
                }
                if (n < batch && !(end && n)) continue;
                jobs_for(n, pack, piece);
                for (int k = 0; k < n; k++) {
                    piece[k].e.at = fs_out_at(f);
                    fs_out_add(f, piece[k].out.s, piece[k].out.n);
                    vec_push(&table, piece[k].e);
                    sb_free(&piece[k].out);
                }
                n = 0;
            }
            vec_push(&counts, table.n - before);
        }
    JsonOut w = { 0 };
    int first = 0, k = 0;
    jw_begin(&w, NULL, '{');
    jw_str(&w, "name", p->name);
    jw_str(&w, "mode", color_mode_ids[p->mode]);
    jw_str(&w, "print", print_ids[p->print]);
    jw_num(&w, "dpi", p->dpi);
    jw_str(&w, "unit", unit_names[p->unit]);
    jw_num(&w, "activeCanvas", p->active);
    jw_begin(&w, "canvases", '[');
    for (int i = 0; i < p->canvas.n; i++) { index_canvas(&w, p->canvas.v[i], &first, counts.v + k); k += p->canvas.v[i]->layer.n; }
    jw_end(&w, ']');
    jw_end(&w, '}');
    Tail t = { .table = fs_out_at(f), .entries = (u32)table.n, .index_size = (u32)w.sb.n, .index_crc = crc32_add(0, w.sb.s, w.sb.n), .version = VERSION };
    fs_out_add(f, table.v, (size_t)table.n * sizeof(Entry));
    t.index = fs_out_at(f);
    fs_out_add(f, w.sb.s, w.sb.n);
    memcpy(t.mark, TAIL, 8);
    fs_out_add(f, &t, sizeof t);
    sb_free(&w.sb);
    vec_free(&table);
    vec_free(&counts);
    mem_free(piece);
    return fs_out_close(f, true);
}

/* ---- opening ---- */

typedef struct { Store *s; const u8 *entry; } Want;
typedef struct { const FsMap *m; Want *v; volatile LONG bad; } Load;

static void unpack(int i, void *ctx)
{
    Load *l = ctx;
    Entry e;
    memcpy(&e, l->v[i].entry, sizeof e);
    int at = store_index(l->v[i].s, e.tx, e.ty);
    u8 *raw = mem_alloc(TILE * TILE * 4);
    Block *b = NULL;
    if (at >= 0 && e.at <= l->m->n && e.size <= l->m->n - e.at && crc32_add(0, l->m->p + e.at, e.size) == e.crc
        && inflate_exact(raw, TILE * TILE * 4, l->m->p + e.at, e.size) && (b = block_new()) != NULL) {
        put_together(raw, b->px);
        b = InterlockedExchangePointer((void *volatile *)&l->v[i].s->at[at], b);
    } else InterlockedIncrement(&l->bad);
    block_free(b);                      /* one that came twice */
    mem_free(raw);
}

static int number(const Json *j, const char *key, int lo, int hi, int def)
{
    double v = json_num(j, key, def);
    return v < lo ? lo : v > hi ? hi : (int)v;
}

static bool read_layer(const Json *j, Canvas *c, const u8 *table, u32 entries, Load *l, int *n)
{
    u32 first = (u32)number(j, "firstBlock", 0, 1 << 30, 0), count = (u32)number(j, "blocks", 0, 1 << 30, 0);
    if (first > entries || count > entries - first) return false;
    Layer a = { .id = doc_new_id(), .blend = blend_find(json_str(j, "blend", "")), .opacity = number(j, "opacity", 0, 100, 100),
                .hidden = json_bool(j, "hidden", false), .locked = json_bool(j, "locked", false), .keep_alpha = json_bool(j, "keepAlpha", false) };
    str_copy(a.name, sizeof a.name, json_str(j, "name", ""));
    int x0 = 0, y0 = 0, x1 = c->tw, y1 = c->th;
    for (u32 i = 0; i < count; i++) {
        Entry e;
        memcpy(&e, table + (first + i) * sizeof e, sizeof e);
        if (abs(e.tx) > 4096 || abs(e.ty) > 4096) return false;
        x0 = imin(x0, e.tx); y0 = imin(y0, e.ty);
        x1 = imax(x1, e.tx + 1); y1 = imax(y1, e.ty + 1);
    }
    a.store = store_new(x0, y0, x1 - x0, y1 - y0);
    vec_push(&c->layer, a);
    for (u32 i = 0; i < count; i++) l->v[(*n)++] = (Want){ a.store, table + (first + i) * sizeof(Entry) };
    return true;
}

static Project *read_index(const Json *j, const u8 *table, u32 entries, Load *l, int *n)
{
    ColorMode mode = CM_RGB;
    Print print = PRINT_COATED;
    for (int i = 0; i < CM_COUNT; i++) if (!strcmp(json_str(j, "mode", ""), color_mode_ids[i])) mode = (ColorMode)i;
    for (int i = 0; i < PRINT_COUNT; i++) if (!strcmp(json_str(j, "print", ""), print_ids[i])) print = (Print)i;
    double dpi = json_num(j, "dpi", 72);
    Project *p = project_new(json_str(j, "name", ""), mode, print, dpi >= 1 && dpi <= 9600 ? dpi : 72, unit_find(json_str(j, "unit", "px")));
    bool ok = true;
    json_each(cj, json_get(j, "canvases")) {
        int w = number(cj, "width", 0, CANVAS_MOST + 1, 0), h = number(cj, "height", 0, CANVAS_MOST + 1, 0);
        if (w < 1 || h < 1 || w > CANVAS_MOST || h > CANVAS_MOST) { ok = false; break; }
        u32 paper = 0;
        const char *s = json_str(cj, "background", NULL);
        if (s && !parse_hex_color(s, &paper)) paper = 0xFFFFFFFF;
        Canvas *c = canvas_make(json_str(cj, "name", ""), w, h, paper, NULL);
        project_add(p, c, p->canvas.n);
        json_each(g, json_get(cj, "guides")) { Guide a = { json_bool(g, "vertical", false), json_num(g, "at", 0) }; vec_push(&c->guide, a); }
        json_each(lj, json_get(cj, "layers")) if (ok) ok = *n + number(lj, "blocks", 0, 1 << 30, 0) <= (int)entries && read_layer(lj, c, table, entries, l, n);
        if (!ok || !c->layer.n) { ok = false; break; }
        c->active = number(cj, "activeLayer", 0, c->layer.n - 1, 0);
    }
    if (ok && p->canvas.n) { p->active = number(j, "activeCanvas", 0, p->canvas.n - 1, 0); return p; }
    project_free(p);
    return NULL;
}

Project *project_load(const char *path, const char **why)
{
    FsMap m;
    Tail t;
    Project *p = NULL;
    *why = "file.error.read";
    if (!fs_map(path, &m)) return NULL;
    *why = "file.error.broken";
    if (m.n >= 8 + sizeof t && !memcmp(m.p, HEAD, 8)) {
        memcpy(&t, m.p + m.n - sizeof t, sizeof t);
        u64 end = m.n - sizeof t;
        if (t.version > VERSION && !memcmp(t.mark, TAIL, 8)) *why = "file.error.newer";
        else if (!memcmp(t.mark, TAIL, 8) && t.index <= end && t.index_size <= end - t.index && t.table <= t.index && t.entries < 1 << 28
                 && (u64)t.entries * sizeof(Entry) <= t.index - t.table && crc32_add(0, m.p + t.index, t.index_size) == t.index_crc) {
            JsonDoc d;
            Load l = { &m, mem_alloc((t.entries + 1) * sizeof(Want)), 0 };
            int n = 0;
            if (json_parse(&d, (const char *)m.p + t.index, t.index_size)) {
                p = read_index(d.root, m.p + t.table, t.entries, &l, &n);
                json_free(&d);
            }
            if (p) jobs_for(n, unpack, &l);
            if (p && l.bad) { project_free(p); p = NULL; }
            mem_free(l.v);
        }
    }
    fs_unmap(&m);
    return p;
}
