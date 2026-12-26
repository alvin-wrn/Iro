#include "files/project_file.h"
#include "core/base64.h"
#include "core/deflate.h"
#include "core/json.h"
#include "doc/compose.h"
#include "doc/dress.h"
#include "doc/live.h"
#include "doc/refs.h"
#include "doc/shape.h"
#include "files/effects_json.h"
#include "files/ink_file.h"
#include "files/rules_json.h"
#include "files/resources.h"
#include "files/zip.h"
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

const char *project_ext(Media m) { return m == MEDIA_PACK ? "irop" : "iro"; }

static const char *const text_stands[TEXT_STANDS] = { "top", "middle", "bottom", "spread" }, *const text_flows[TEXT_FLOWS] = { "across", "down", "upright" }, *const text_places[TEXT_PLACES] = { "free", "along", "inside" };
static const char *const text_aligns[TEXT_ALIGNS] = { "left", "center", "right" };
#define INNER "project.iro"             /* its name in the archive of a self-contained one */

/* ---- saving ---- */

/* The project by itself, or as one entry of an archive; places count from its beginning. */
typedef struct { FsOut *f; ZipOut *z; u64 base; } Out;
static void add(Out *o, const void *data, size_t n) { if (o->z) zip_add(o->z, data, n); else fs_out_add(o->f, data, n); }
static u64 at(const Out *o) { return fs_out_at(o->f) - o->base; }

static void preview(Out *o, const Project *p, JsonOut *w)
{
    const Canvas *c = p->canvas.v[p->active];
    double cw = c->w * p->aspect, k = PREVIEW / fmax(cw, c->h);
    int pw = iclamp((int)(cw * fmin(k, 1) + .5), 1, PREVIEW), ph = iclamp((int)(c->h * fmin(k, 1) + .5), 1, PREVIEW);
    size_t n = (size_t)pw * (size_t)ph * 4;
    u32 *px = mem_alloc(n);
    StrBuf b = { 0 };
    compose_preview(c, pw, ph, px, p->mode, p->print);
    deflate_piece(&b, px, n, true);
    jw_begin(w, "preview", '[');
    double v[] = { pw, ph, (double)at(o), (double)b.n };
    for (int i = 0; i < 4; i++) jw_num(w, NULL, v[i]);
    jw_end(w, ']');
    add(o, b.s, b.n);
    sb_free(&b);
    mem_free(px);
}

typedef struct { const Block *b; Entry e; StrBuf out; int layer; bool none; } Piece;      /* layer: among those of all the canvases */

static bool blank(const Block *b)
{
    for (int i = 0; i < TILE * TILE; i++) if (b->px[i]) return false;
    return true;
}

static void pack(int i, void *ctx)
{
    Piece *p = (Piece *)ctx + i;
    if ((p->none = blank(p->b))) return;
    u8 *raw = mem_alloc(TILE * TILE * 4);
    take_apart(p->b->px, raw);
    deflate_piece(&p->out, raw, TILE * TILE * 4, true);
    p->e.size = (u32)p->out.n;
    p->e.crc = crc32_add(0, p->out.s, p->out.n);
    mem_free(raw);
}

static void hex(JsonOut *w, const char *key, u32 c)
{
    char s[16];
    snprintf(s, sizeof s, "#%06X", c & 0xFFFFFF);
    jw_str(w, key, s);
}

/* How many nodes each curve has, and then six numbers each: what pulls from before, itself, and what pulls to the next. */
static void index_nodes(JsonOut *w, const Form *f)
{
    jw_begin(w, "curves", '[');
    for (int k = 0; k < f->loops; k++) jw_num(w, NULL, f->loop[k].n);
    jw_end(w, ']');
    jw_begin(w, "nodes", '[');
    for (int k = 0; k < f->nodes; k++) for (int q = 0; q < 6; q++) jw_num(w, NULL, f->node[k].p[q / 2][q & 1]);
    jw_end(w, ']');
}

static void index_open(JsonOut *w, const Form *f)
{
    jw_begin(w, "open", '[');                   /* which ones do not come back to their first node, from 0 */
    for (int k = 0; k < f->loops; k++) if (f->loop[k].open) jw_num(w, NULL, k);
    jw_end(w, ']');
}

static void index_shape(JsonOut *w, const Origin *o)
{
    const Form *f = origin_shape(o);
    if (o->color >> 24) hex(w, "fill", o->color);
    if (o->line > 0) {
        hex(w, "stroke", o->ink);
        jw_num(w, "strokeWidth", o->line);
        jw_str(w, "cap", cap_ids[o->cap]);
        jw_str(w, "join", join_ids[o->join]);
    }
    if (o->round > 0) jw_num(w, "round", o->round);
    if (!f) return;
    index_nodes(w, f);
    index_open(w, f);
}

/* Where a text goes, and with which other fonts. */
static void index_ways(JsonOut *w, const Origin *o)
{
    if (o->high > 0) jw_num(w, "high", o->high);
    if (o->stand) jw_str(w, "stand", text_stands[o->stand]);
    if (o->flow) jw_str(w, "flow", text_flows[o->flow]);
    if (o->rightward) jw_bool(w, "rightward", true);
    if (o->fill) jw_bool(w, "fill", true);
    if (o->place && o->rail) {
        jw_str(w, "place", text_places[o->place]);
        jw_begin(w, "rail", '{');
        index_nodes(w, o->rail);
        index_open(w, o->rail);
        jw_end(w, '}');
        if (o->slide != 0) jw_num(w, "slide", o->slide);
        if (o->rise != 0) jw_num(w, "rise", o->rise);
    }
    if (!o->spares) return;
    jw_begin(w, "fallbacks", '[');
    for (int i = 0; i < o->spares; i++) {
        jw_begin(w, NULL, '{');
        jw_str(w, "resource", o->spare[i].res);
        jw_str(w, "family", o->spare[i].family);
        jw_str(w, "style", o->spare[i].style);
        jw_num(w, "face", o->spare[i].face);
        jw_end(w, '}');
    }
    jw_end(w, ']');
}

static void index_forms(JsonOut *w, const Origin *o)
{
    jw_begin(w, "letters", '[');
    for (int i = 0; i < o->forms; i++) {
        const Form *f = o->form[i].f;
        char c[8];
        c[utf8_put(c, f->cp)] = 0;
        jw_begin(w, NULL, '{');
        jw_str(w, "letter", c);
        jw_str(w, "name", f->name);
        jw_bool(w, "all", o->form[i].all);
        jw_num(w, "advance", f->advance);
        index_nodes(w, f);
        jw_end(w, '}');
    }
    jw_end(w, ']');
    if (!o->picks) return;
    jw_begin(w, "exceptions", '[');
    for (int i = 0; i < o->picks; i++) {
        jw_begin(w, NULL, '{');
        jw_num(w, "at", o->pick[i].at);
        int which = 0;                          /* by its place, from 1; 0, that of the font */
        for (int k = 0; k < o->forms; k++) if (o->form[k].f->id == o->pick[i].form) which = k + 1;
        jw_num(w, "letter", which);
        jw_end(w, '}');
    }
    jw_end(w, ']');
}

static void index_touches(JsonOut *w, const Origin *o)
{
    jw_begin(w, "retouches", '[');
    for (int i = 0; i < o->touches; i++) {
        const Retouch *r = o->touch[i].r;
        StrBuf z = { 0 };
        deflate_piece(&z, r->paint, (size_t)r->w * (size_t)r->h * 6, true);
        char *s = base64_of(z.s, z.n);
        jw_begin(w, NULL, '{');
        jw_num(w, "at", o->touch[i].at);
        jw_num(w, "width", r->w);
        jw_num(w, "height", r->h);
        jw_begin(w, "matrix", '[');
        for (int k = 0; k < (affine_bends(r->m) ? 9 : 6); k++) jw_num(w, NULL, r->m[k]);
        jw_end(w, ']');
        jw_begin(w, "box", '[');
        for (int k = 0; k < 4; k++) jw_num(w, NULL, r->box[k]);
        jw_end(w, ']');
        jw_str(w, "pixels", s);
        jw_end(w, '}');
        mem_free(s);
        sb_free(&z);
    }
    jw_end(w, ']');
}

static void index_origin(JsonOut *w, const Origin *o)
{
    jw_begin(w, "origin", '{');
    jw_str(w, "kind", o->kind == ORIGIN_TEXT ? "text" : o->kind == ORIGIN_SHAPE ? "shape" : "image");
    if (o->kind != ORIGIN_SHAPE) jw_str(w, "resource", o->res);
    jw_begin(w, "matrix", '[');
    for (int i = 0; i < (affine_bends(o->m) ? 9 : 6); i++) jw_num(w, NULL, o->m[i]);
    jw_end(w, ']');
    if (o->kind == ORIGIN_IMAGE) { jw_num(w, "width", o->w); jw_num(w, "height", o->h); }
    else if (o->kind == ORIGIN_SHAPE) index_shape(w, o);
    else {
        jw_str(w, "text", o->text ? o->text : "");
        jw_str(w, "family", o->family);
        jw_str(w, "style", o->style);
        jw_num(w, "face", o->face);
        jw_num(w, "size", o->size);
        jw_num(w, "leading", o->leading);
        jw_num(w, "tracking", o->tracking);
        if (o->wide > 0) jw_num(w, "wide", o->wide);
        jw_str(w, "align", text_aligns[o->align]);
        hex(w, "color", o->color);
        index_ways(w, o);
        if (o->forms) index_forms(w, o);
        if (o->touches) index_touches(w, o);
    }
    jw_end(w, '}');
}

/* A byte for each tile, 0, 1 for all 255, or 2; and then those that are 2. */
static void index_mask(Out *o, JsonOut *w, const Layer *l)
{
    const Cover *c = l->mask;
    size_t n = (size_t)c->w * (size_t)c->h, some = 0;
    for (size_t i = 0; i < n; i++) some += c->at[i] && c->at[i] != &cover_full;
    size_t raw = n + some * TILE * TILE;
    u8 *all = mem_alloc(raw), *to = all + n;
    for (size_t i = 0; i < n; i++) {
        all[i] = !c->at[i] ? 0 : c->at[i] == &cover_full ? 1 : 2;
        if (all[i] == 2) { memcpy(to, c->at[i]->v, TILE * TILE); to += TILE * TILE; }
    }
    StrBuf z = { 0 };
    deflate_piece(&z, all, raw, true);
    mem_free(all);
    jw_begin(w, "mask", '{');
    jw_num(w, "x", c->x0);
    jw_num(w, "y", c->y0);
    jw_num(w, "width", c->w);
    jw_num(w, "height", c->h);
    jw_bool(w, "outside", c->outside != 0);
    if (l->mask_off) jw_bool(w, "off", true);
    jw_num(w, "place", (double)at(o));
    jw_num(w, "size", (double)z.n);
    jw_num(w, "length", (double)raw);
    jw_num(w, "crc", crc32_add(0, z.s, z.n));
    jw_end(w, '}');
    add(o, z.s, z.n);
    sb_free(&z);
}

/* ---- how it was painted ---- */

#define CHUNK (1u << 20)
typedef struct { const char *p; size_t n; StrBuf *out; int many; } Chunks;
static void squeeze(int i, void *ctx)
{
    const Chunks *c = ctx;
    size_t from = (size_t)i * CHUNK;
    deflate_piece(&c->out[i], c->p + from, c->n - from < CHUNK ? c->n - from : CHUNK, i == c->many - 1);
}

static void index_ink(Out *o, JsonOut *w, const Store *s)
{
    StrBuf all = { 0 };
    ink_pack(s->ink, s, &all);
    if (all.n && all.n < 1u << 30) {
        Chunks c = { all.s, all.n, NULL, (int)((all.n + CHUNK - 1) / CHUNK) };
        c.out = mem_alloc((size_t)c.many * sizeof *c.out);
        jobs_for(c.many, squeeze, &c);
        u64 from = at(o), size = 0;
        u32 crc = 0;
        for (int i = 0; i < c.many; i++) { add(o, c.out[i].s, c.out[i].n); size += c.out[i].n; crc = crc32_add(crc, c.out[i].s, c.out[i].n); sb_free(&c.out[i]); }
        mem_free(c.out);
        jw_begin(w, "strokes", '{');
        jw_num(w, "place", (double)from);
        jw_num(w, "size", (double)size);
        jw_num(w, "length", (double)all.n);
        jw_num(w, "crc", crc);
        jw_end(w, '}');
    }
    sb_free(&all);
}

/* In the file guides are called by their order in the canvas, from 1. */
static int guide_name(const Canvas *c, u32 id) { return canvas_find_guide(c, id) + 1; }

/* That number, the layer it goes with, and how it is seen. */
static void index_guide(JsonOut *w, const Canvas *c, const Guide *g)
{
    jw_num(w, "id", guide_name(c, g->id));
    if (g->layer) jw_num(w, "layer", canvas_find_layer(c, g->layer));
    if (g->name[0]) jw_str(w, "name", g->name);
    if (g->color) hex(w, "color", g->color);
    if (g->hidden) jw_bool(w, "hidden", true);
    if (g->locked) jw_bool(w, "locked", true);
}

/* From the top down; how deep each one is says what it is in. */
static void index_tree(JsonOut *w, const Canvas *c)
{
    jw_begin(w, "tree", '[');
    for (int i = 0; i < c->tree.n; i++) {
        const Nested *n = &c->tree.v[i];
        jw_begin(w, NULL, '{');
        if (n->depth) jw_num(w, "depth", n->depth);
        if (n->kind == NEST_LAYER) jw_num(w, "layer", canvas_find_layer(c, n->id));
        if (n->kind == NEST_GUIDE) jw_num(w, "guide", guide_name(c, n->id));
        if (n->kind == NEST_GROUP) {
            const Group *g = &c->group.v[canvas_find_group(c, n->id)];
            jw_str(w, "group", g->name);
            if (g->hidden) jw_bool(w, "hidden", true);
            if (g->locked) jw_bool(w, "locked", true);
            if (g->folded) jw_bool(w, "folded", true);
        }
        jw_end(w, '}');
    }
    jw_end(w, ']');
}

static void index_end(JsonOut *w, const char *key, const Canvas *c, const End *e)
{
    jw_begin(w, key, '{');
    if (e->kind == END_GUIDE) jw_num(w, "guide", guide_name(c, e->id));
    if (e->kind == END_GUIDE && e->part >= KEY_POINT) jw_num(w, "point", e->part - KEY_POINT);
    else if (e->kind == END_GUIDE && e->part) jw_str(w, "part", key_ids[e->part]);
    if (e->kind == END_CANVAS) jw_str(w, "canvas", spot_ids[e->part]);
    if (e->kind == END_LAYER) {
        jw_num(w, "layer", canvas_find_layer(c, e->id));
        if (e->part) jw_str(w, "part", spot_ids[e->part - 1]);
        if (e->part > SPOT_LEFT) jw_num(w, "angle", e->angle);
        jw_num(w, "x", e->x);
        jw_num(w, "y", e->y);
    }
    jw_end(w, '}');
}

static const char *const alongs[ALONG_KINDS] = { "line", "x", "y" };

static void index_relations(JsonOut *w, const Canvas *c)
{
    if (!c->relation.n) return;
    jw_begin(w, "relations", '[');
    for (int i = 0; i < c->relation.n; i++) {
        const Relation *r = &c->relation.v[i];
        jw_begin(w, NULL, '{');
        jw_str(w, "kind", relation_ids[r->kind]);
        if (r->along) jw_str(w, "along", alongs[r->along]);
        index_end(w, "from", c, &r->a);
        index_end(w, "to", c, &r->b);
        if (r->kind == REL_DISTANCE || r->kind == REL_ANGLE) jw_num(w, "value", r->value);
        if (r->inside) jw_bool(w, "inside", true);
        if (r->away) jw_num(w, "away", r->away);
        jw_end(w, '}');
    }
    jw_end(w, ']');
}

static void index_live(JsonOut *w, const Canvas *c, const Live *v)
{
    jw_begin(w, "shows", '{');
    jw_num(w, "layer", canvas_find_layer(c, v->of));
    if (canvas_find_guide(c, v->axis) >= 0) jw_num(w, "guide", guide_name(c, v->axis));
    jw_bool(w, "mirror", v->flip);
    jw_num(w, "x", v->x);
    jw_num(w, "y", v->y);
    jw_num(w, "angle", v->angle);
    jw_num(w, "size", v->size);
    jw_num(w, "aroundX", v->px);
    jw_num(w, "aroundY", v->py);
    jw_end(w, '}');
}

static void index_refs(JsonOut *w, u8 refs)
{
    if (!refs) return;
    jw_begin(w, "references", '[');
    for (int i = 0; i < REF_GROUPS; i++) if (refs >> i & 1) jw_str(w, NULL, ref_ids[i]);
    jw_end(w, ']');
}

static u8 read_refs(const Json *j)
{
    int refs = 0;
    json_each(v, json_get(j, "references")) for (int i = 0; i < REF_GROUPS; i++) if (v->type == JSON_STR && !strcmp(v->str, ref_ids[i])) refs |= 1 << i;
    return (u8)refs;
}

static void index_canvas(Out *o, JsonOut *w, const Canvas *c, int *first, const int *counts)
{
    jw_begin(w, NULL, '{');
    jw_str(w, "name", c->name);
    jw_num(w, "width", c->w);
    jw_num(w, "height", c->h);
    if (c->paper) hex(w, "background", c->paper);
    jw_num(w, "activeLayer", c->active);
    jw_begin(w, "guides", '[');
    int many[3] = { 0 };                /* straight up or across, other lines and arcs, and curves */
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        double at;
        char axis = guide_axis(g, &at);
        many[axis ? 0 : g->shape == GUIDE_CURVE ? 2 : 1]++;
        if (!axis) continue;
        jw_begin(w, NULL, '{');
        jw_bool(w, "vertical", axis == 'x');
        jw_num(w, "at", at);
        jw_num(w, "along", axis == 'x' ? g->y : g->x);
        index_guide(w, c, g);
        jw_end(w, '}');
    }
    jw_end(w, ']');
    /* apart, so that an older Iro does not take them for straight ones */
    if (many[1]) jw_begin(w, "freeGuides", '[');
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        double at;
        if (guide_axis(g, &at) || g->shape == GUIDE_CURVE) continue;
        jw_begin(w, NULL, '{');
        jw_num(w, "x", g->x);
        jw_num(w, "y", g->y);
        jw_num(w, "angle", g->angle);
        if (g->length) jw_num(w, "length", g->length);
        if (g->shape == GUIDE_ARC) { jw_num(w, "radius", g->radius); jw_num(w, "sweep", g->sweep); }
        index_guide(w, c, g);
        jw_end(w, '}');
    }
    if (many[1]) jw_end(w, ']');
    if (many[2]) jw_begin(w, "curves", '[');
    for (int i = 0; i < c->guide.n; i++) {
        const Guide *g = &c->guide.v[i];
        if (g->shape != GUIDE_CURVE) continue;
        jw_begin(w, NULL, '{');
        jw_str(w, "kind", curve_ids[g->curve->kind]);
        if (g->curve->closed) jw_bool(w, "closed", true);
        jw_begin(w, "points", '[');
        for (int k = 0; k < g->curve->n * 2; k++) jw_num(w, NULL, g->curve->pt[k / 2][k & 1]);
        jw_end(w, ']');
        index_guide(w, c, g);
        jw_end(w, '}');
    }
    if (many[2]) jw_end(w, ']');
    index_refs(w, c->marks);
    index_tree(w, c);
    index_relations(w, c);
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
        if (l->origin) index_origin(w, l->origin);
        if (l->fx && l->fx->n) effects_write(w, l->fx);
        if (l->mask) index_mask(o, w, l);
        if (l->store->ink && !l->origin && !l->live.of) index_ink(o, w, l->store);
        index_refs(w, l->marks);
        if (l->angle) jw_num(w, "angle", l->angle);
        if (l->follow) jw_num(w, "follows", canvas_find_layer(c, l->follow));
        if (l->twins) jw_num(w, "sameText", l->twins);
        if (l->live.of) index_live(w, c, &l->live);
        if (l->rest[0] || l->rest[1]) { jw_num(w, "restX", l->rest[0]); jw_num(w, "restY", l->rest[1]); }
        *first += counts[i];
        jw_end(w, '}');
    }
    jw_end(w, ']');
    jw_end(w, '}');
}

typedef VEC(Entry) Table;

static void put_pieces(Out *f, Piece *piece, int n, Table *table, int *counts)
{
    jobs_for(n, pack, piece);
    for (int k = 0; k < n; k++) {
        if (piece[k].none) continue;
        piece[k].e.at = at(f);
        add(f, piece[k].out.s, piece[k].out.n);
        vec_push(table, piece[k].e);
        counts[piece[k].layer]++;
        sb_free(&piece[k].out);
    }
}

static void write(const Project *p, Out *f, char (*rel)[520])
{
    Table table = { 0 };
    VEC(int) counts = { 0 };
    int batch = jobs_workers() * 4 + 4, n = 0;
    Piece *piece = mem_alloc((size_t)batch * sizeof *piece);
    add(f, HEAD, 8);
    /* as many at a time as fill the workers, whatever layers they are of */
    for (int ci = 0; ci < p->canvas.n; ci++)
        for (int li = 0; li < p->canvas.v[ci]->layer.n; li++) {
            const Store *s = p->canvas.v[ci]->layer.v[li].store;
            vec_push(&counts, 0);
            for (int i = 0; i < s->w * s->h; i++) {
                if (!s->at[i]) continue;
                piece[n++] = (Piece){ .b = s->at[i], .e = { .tx = s->x0 + i % s->w, .ty = s->y0 + i / s->w }, .layer = counts.n - 1 };
                if (n == batch) { put_pieces(f, piece, n, &table, counts.v); n = 0; }
            }
        }
    put_pieces(f, piece, n, &table, counts.v);
    JsonOut w = { 0 };
    int first = 0, k = 0;
    jw_begin(&w, NULL, '{');
    jw_str(&w, "name", p->name);
    jw_str(&w, "mode", color_mode_ids[p->mode]);
    jw_str(&w, "print", print_ids[p->print]);
    jw_num(&w, "dpi", p->dpi);
    jw_str(&w, "unit", unit_names[p->unit]);
    jw_num(&w, "pixelAspect", p->aspect);
    jw_str(&w, "media", media_ids[p->media]);
    preview(f, p, &w);
    if (p->res.n) {
        jw_begin(&w, "resources", '[');
        for (int i = 0; i < p->res.n; i++) {
            jw_begin(&w, NULL, '{');
            jw_str(&w, "name", p->res.v[i].name);
            jw_str(&w, "path", rel[i]);
            if (p->res.v[i].by_itself) jw_bool(&w, "byItself", true);
            jw_end(&w, '}');
        }
        jw_end(&w, ']');
    }
    rules_write(&w, p);
    jw_num(&w, "activeCanvas", p->active);
    jw_begin(&w, "canvases", '[');
    for (int i = 0; i < p->canvas.n; i++) { index_canvas(f, &w, p->canvas.v[i], &first, counts.v + k); k += p->canvas.v[i]->layer.n; }
    jw_end(&w, ']');
    jw_end(&w, '}');
    Tail t = { .table = at(f), .entries = (u32)table.n, .index_size = (u32)w.sb.n, .index_crc = crc32_add(0, w.sb.s, w.sb.n), .version = VERSION };
    add(f, table.v, (size_t)table.n * sizeof(Entry));
    t.index = at(f);
    add(f, w.sb.s, w.sb.n);
    memcpy(t.mark, TAIL, 8);
    add(f, &t, sizeof t);
    sb_free(&w.sb);
    vec_free(&table);
    vec_free(&counts);
    mem_free(piece);
}

bool project_save(const Project *p, const char *path, int *missing)
{
    MovedVec moved = { 0 };
    FsOut *f = fs_out_open(path);
    if (!f) return false;
    char (*rel)[520] = mem_alloc((size_t)(p->res.n + 1) * sizeof *rel);
    ZipOut z = { .f = f };
    Out o = { .f = f, .z = p->media == MEDIA_PACK ? &z : NULL };
    *missing = 0;
    if (o.z) {
        *missing = resources_to_zip(p, &z, path, rel, &moved);
        zip_begin(&z, INNER);
        o.base = fs_out_at(f);
    } else if (p->media == MEDIA_FOLDER) {
        char folder[1024];
        str_copy(folder, sizeof folder, path);
        char *cut = strrchr(folder, '\\');
        if (cut) *cut = 0;
        *missing = resources_to_folder(p, folder, rel, &moved);
    } else
        for (int i = 0; i < p->res.n; i++) { resource_where(p, &p->res.v[i], rel[i], sizeof rel[i]); *missing += !resource_exists(p, &p->res.v[i]); }
    write(p, &o, rel);
    bool ok = true;
    if (o.z) { zip_end(&z); ok = zip_close(&z); }
    ok = fs_out_close(f, ok);
    if (ok) resources_moved(&moved); else vec_free(&moved);
    mem_free(rel);
    return ok;
}

/* ---- opening ---- */

typedef struct { Store *s; const u8 *entry; } Want;
typedef struct { Store *s; u64 from, size, length; u32 crc; } Painted;
typedef struct { const FsMap *m; Want *v; VEC(Painted) painted; volatile LONG bad; } Load;

/* When all its pixels are there. One that says what this Iro does not know is only not remembered. */
static void repaint(int i, void *ctx)
{
    Load *l = ctx;
    const Painted *k = &l->painted.v[i];
    if (k->from > l->m->n || k->size > l->m->n - k->from || !k->length || k->length >= 1u << 30 || crc32_add(0, l->m->p + k->from, (size_t)k->size) != k->crc) { InterlockedIncrement(&l->bad); return; }
    u8 *all = malloc((size_t)k->length);
    if (all && inflate_exact(all, (size_t)k->length, l->m->p + k->from, (size_t)k->size)) k->s->ink = ink_unpack(all, (size_t)k->length, k->s);
    free(all);
}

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

static bool numbers(const Json *j, double *v, int n)
{
    int i = 0;
    json_each(m, j) { if (i < n) v[i] = m->num; i++; }
    for (int k = 0; k < n && i == n; k++) if (!isfinite(v[k]) || fabs(v[k]) > 1e7) return false;
    return i == n;
}

/* Six numbers, or nine when it is seen in perspective. */
static bool matrix(const Json *j, double m[static 9])
{
    memset(m, 0, 9 * sizeof *m);
    if (numbers(j, m, 9)) return true;
    memset(m, 0, 9 * sizeof *m);
    return numbers(j, m, 6);
}

/* Those that make no sense are left out: the text is worth more than they are. */
static Origin *read_touches(const Json *j, Origin *o)
{
    if (!j || o->kind != ORIGIN_TEXT) return o;
    VEC(Touch) all = { 0 };
    int n = (int)strlen(o->text);
    json_each(m, j) {
        int at = number(m, "at", 0, INT_MAX, 0), w = number(m, "width", 0, CANVAS_MOST * 2, 0), h = number(m, "height", 0, CANVAS_MOST * 2, 0);
        size_t size;
        if (at >= n || ((u8)o->text[at] & 0xC0) == 0x80 || !w || !h || (i64)w * h > 1 << 28) continue;
        u8 *z = base64_read(json_str(m, "pixels", ""), &size);
        Retouch *r = z ? retouch_new(w, h) : NULL;
        if (r && matrix(json_get(m, "matrix"), r->m) && numbers(json_get(m, "box"), r->box, 4) && inflate_exact(r->paint, (size_t)w * (size_t)h * 6, z, size))
            vec_push(&all, ((Touch){ at, r }));
        else retouch_free(r);
        mem_free(z);
    }
    Origin like = *o;
    like.touch = all.v;
    like.touches = all.n;
    Origin *out = origin_new(&like, NULL);
    origin_free(o);
    for (int i = 0; i < all.n; i++) retouch_free(all.v[i].r);
    vec_free(&all);
    return out;
}

/* All its nodes, or none if they are not right. */
static void read_nodes(const Json *j, Form *f)
{
    int n = 0, loops = 0, k = 0;
    json_each(v, json_get(j, "nodes")) { if (v->type != JSON_NUM || !isfinite(v->num) || fabs(v->num) > (f->plane ? 1e6 : 1000)) return; n++; }
    if (!n || n % 6 || n > 6 * 100000) return;
    n /= 6;
    json_each(v, json_get(j, "curves")) { if (v->type != JSON_NUM || !(v->num >= 2 && v->num <= n)) return; loops++; k += (int)v->num; if (k > n) return; }
    if (k != n) return;
    f->node = mem_realloc(f->node, (size_t)n * sizeof *f->node);
    f->loop = mem_realloc(f->loop, (size_t)loops * sizeof *f->loop);
    f->nodes = n;
    k = 0;
    json_each(v, json_get(j, "nodes")) { f->node[k / 6].p[k % 6 / 2][k & 1] = v->num; k++; }
    for (k = 0; k < n; k++) f->node[k].id = doc_new_id();
    k = 0;
    json_each(v, json_get(j, "curves")) { f->loop[f->loops++] = (FormLoop){ k, (int)v->num, false }; k += (int)v->num; }
    if (f->plane) json_each(v, json_get(j, "open")) if (v->type == JSON_NUM && v->num >= 0 && v->num < f->loops) f->loop[(int)v->num].open = true;
}

static Origin *read_shape(const Json *j, Origin *o)
{
    const char *cap = json_str(j, "cap", ""), *join = json_str(j, "join", "");
    if (!parse_hex_color(json_str(j, "fill", ""), &o->color)) o->color = 0;
    if (!parse_hex_color(json_str(j, "stroke", ""), &o->ink)) o->ink = 0xFF000000;
    double line = json_num(j, "strokeWidth", 0), corner = json_num(j, "round", 0);
    o->line = isfinite(line) ? fmin(1e6, fmax(0, line)) : 0;
    o->round = isfinite(corner) ? fmin(1e6, fmax(0, corner)) : 0;
    for (int i = 0; i < CAPS; i++) if (!strcmp(cap, cap_ids[i])) o->cap = (LineCap)i;
    for (int i = 0; i < JOINS; i++) if (!strcmp(join, join_ids[i])) o->join = (LineJoin)i;
    Form *f = shape_empty();
    read_nodes(j, f);
    Origin *made = f->loops ? shape_origin(o, f, NULL) : NULL;
    form_free(f);
    return made;
}

static double within(const Json *j, const char *key, double lo, double hi)
{
    double v = json_num(j, key, 0);
    return isfinite(v) ? fmin(hi, fmax(lo, v)) : 0;
}

static int one_of(const Json *j, const char *key, const char *const *ids, int n)
{
    const char *s = json_str(j, key, "");
    for (int i = 0; i < n; i++) if (!strcmp(s, ids[i])) return i;
    return 0;
}

/* What it holds is let go of by whoever asked for it. */
static void read_ways(const Json *j, Origin *o)
{
    o->high = within(j, "high", 0, 1e6);
    o->stand = (TextStand)one_of(j, "stand", text_stands, TEXT_STANDS);
    o->flow = (TextFlow)one_of(j, "flow", text_flows, TEXT_FLOWS);
    o->rightward = json_bool(j, "rightward", false);
    o->fill = json_bool(j, "fill", false);
    o->place = (TextPlace)one_of(j, "place", text_places, TEXT_PLACES);
    o->slide = within(j, "slide", -1e6, 1e6);
    o->rise = within(j, "rise", -1e6, 1e6);
    if (o->place) {
        o->rail = shape_empty();
        read_nodes(json_get(j, "rail"), o->rail);
        if (!o->rail->loops) { form_free(o->rail); o->rail = NULL; o->place = TEXT_FREE; }
    }
    VEC(Spare) all = { 0 };
    json_each(m, json_get(j, "fallbacks")) {
        Spare s = { .face = number(m, "face", 0, 1000, 0) };
        str_copy(s.res, sizeof s.res, json_str(m, "resource", ""));
        str_copy(s.family, sizeof s.family, json_str(m, "family", ""));
        str_copy(s.style, sizeof s.style, json_str(m, "style", ""));
        if (s.res[0] || s.family[0]) vec_push(&all, s);
    }
    o->spare = all.v;
    o->spares = all.n;
}

static Origin *read_forms(const Json *letters, const Json *picks, Origin *o)
{
    json_each(m, letters) {
        const char *c = json_str(m, "letter", "");
        double advance = json_num(m, "advance", 1);
        Form *f = form_new(NULL);       /* one without anything keeps its place: others are counted from it */
        read_nodes(m, f);
        f->advance = isfinite(advance) ? fmin(100, fmax(0, advance)) : 1;
        str_copy(f->name, sizeof f->name, json_str(m, "name", c));
        f->cp = *c ? utf8_next(&c) : 0;
        Origin *n = origin_with(o, f, json_bool(m, "all", false));
        form_free(f);
        origin_free(o);
        o = n;
    }
    int n = (int)strlen(o->text);
    VEC(Pick) all = { 0 };
    json_each(m, picks) {
        int at = number(m, "at", 0, INT_MAX, 0);
        int which = number(m, "letter", 0, INT_MAX, 0);
        if (at < n && ((u8)o->text[at] & 0xC0) != 0x80 && which <= o->forms) vec_push(&all, ((Pick){ at, which ? o->form[which - 1].f->id : 0 }));
    }
    if (!all.n) return o;
    Origin like = *o;
    like.pick = all.v;
    like.picks = all.n;
    Origin *out = origin_new(&like, NULL);
    origin_free(o);
    vec_free(&all);
    return out;
}

/* NULL when it makes no sense: then the layer is a painted one. */
static Origin *read_origin(const Json *j)
{
    const char *kind = json_str(j, "kind", "");
    Origin o = { .kind = !strcmp(kind, "text") ? ORIGIN_TEXT : !strcmp(kind, "shape") ? ORIGIN_SHAPE : ORIGIN_IMAGE };
    Affine a, back;
    if (!j || (o.kind == ORIGIN_IMAGE && strcmp(json_str(j, "kind", ""), "image"))) return NULL;
    if (!matrix(json_get(j, "matrix"), o.m) || fabs(o.m[0] * o.m[4] - o.m[1] * o.m[3]) < 1e-12) return NULL;
    memcpy(a.m, o.m, sizeof a.m);
    if (!affine_invert(&a, &back)) return NULL;
    if (o.kind == ORIGIN_SHAPE) return read_shape(j, &o);
    str_copy(o.res, sizeof o.res, json_str(j, "resource", ""));
    o.w = number(j, "width", 0, CANVAS_MOST, 0);
    o.h = number(j, "height", 0, CANVAS_MOST, 0);
    if (o.kind == ORIGIN_IMAGE) return o.w && o.h ? origin_new(&o, NULL) : NULL;
    str_copy(o.family, sizeof o.family, json_str(j, "family", ""));
    str_copy(o.style, sizeof o.style, json_str(j, "style", ""));
    o.face = number(j, "face", 0, 1000, 0);
    o.size = fmin(20000, fmax(.1, json_num(j, "size", 48)));
    o.leading = fmin(20, fmax(0, json_num(j, "leading", 0)));
    o.tracking = fmin(10000, fmax(-1000, json_num(j, "tracking", 0)));
    o.wide = fmin(1e6, fmax(0, json_num(j, "wide", 0)));
    for (int i = 0; i < TEXT_ALIGNS; i++) if (!strcmp(json_str(j, "align", ""), text_aligns[i])) o.align = (TextAlign)i;
    if (!parse_hex_color(json_str(j, "color", ""), &o.color)) o.color = 0xFF000000;
    read_ways(j, &o);
    Origin *made = origin_new(&o, json_str(j, "text", ""));
    form_free(o.rail);
    mem_free(o.spare);
    return read_touches(json_get(j, "retouches"), read_forms(json_get(j, "letters"), json_get(j, "exceptions"), made));
}

/* False when it is broken. */
static bool read_mask(const Json *j, const FsMap *m, const Canvas *c, Layer *l)
{
    if (!j) return true;
    double from = json_num(j, "place", -1), size = json_num(j, "size", 0), length = json_num(j, "length", 0);
    int x = number(j, "x", -4096, 0, 0), y = number(j, "y", -4096, 0, 0), w = number(j, "width", 0, 8192, 0), h = number(j, "height", 0, 8192, 0);
    size_t n = (size_t)w * (size_t)h, some = 0;
    if (x + w < c->tw || y + h < c->th || !(from >= 0 && size > 0 && from + size <= (double)m->n) || !(length >= (double)n && length <= (double)(1u << 31))) return false;
    if (crc32_add(0, m->p + (u64)from, (size_t)size) != (u32)json_num(j, "crc", 0)) return false;
    u8 *all = malloc((size_t)length);
    bool ok = all && inflate_exact(all, (size_t)length, m->p + (u64)from, (size_t)size);
    for (size_t i = 0; ok && i < n; i++) some += all[i] == 2;
    ok = ok && n + some * TILE * TILE == (size_t)length;
    if (ok) {
        const u8 *px = all + n;
        l->mask = cover_new(x, y, w, h, false);
        l->mask->outside = json_bool(j, "outside", false) ? 255 : 0;
        l->mask_off = json_bool(j, "off", false);
        for (int i = 0; i < w * h; i++) {
            if (all[i] == 1) l->mask->at[i] = &cover_full;
            if (all[i] != 2) continue;
            u8 *to = cover_own(l->mask, i);
            if (to) memcpy(to, px, TILE * TILE);
            px += TILE * TILE;
        }
    }
    free(all);
    return ok;
}

/* Numbers of the file become those of this session. */
static void read_links(Project *p)
{
    typedef struct { u32 from, to; } Pair;
    VEC(Pair) known = { 0 };
    for (int i = 0; i < p->canvas.n; i++) {
        Canvas *c = p->canvas.v[i];
        for (int k = 0; k < c->layer.n; k++) {
            Layer *l = &c->layer.v[k];
            int to = (int)l->follow - 1, q = 0;
            l->follow = 0;
            int of = (int)l->live.of - 1;
            l->live.of = of >= 0 && of < c->layer.n && of != k ? c->layer.v[of].id : 0;
            if (l->live.of) continue;
            if (to >= 0 && to < c->layer.n && to != k && !canvas_follows(c, c->layer.v[to].id, l->id)) l->follow = c->layer.v[to].id;
            if (!l->twins) continue;
            while (q < known.n && known.v[q].from != l->twins) q++;
            if (q == known.n) vec_push(&known, ((Pair){ l->twins, doc_new_id() }));
            l->twins = known.v[q].to;
        }
    }
    vec_free(&known);
}

/* Within what makes sense for a place. */
static double far_num(const Json *j, const char *key) { return fmin(1e6, fmax(-1e6, json_num(j, key, 0))); }

static End read_end(const Json *j, const Canvas *c)
{
    if (json_get(j, "guide")) {
        End e = { .kind = END_GUIDE, .id = (u32)number(j, "guide", 0, INT_MAX, 0) };
        for (int i = 1; i < KEYS; i++) if (!strcmp(json_str(j, "part", ""), key_ids[i])) e.part = i;
        if (json_get(j, "point")) e.part = KEY_POINT + number(j, "point", 0, 1 << 30, 0);
        return e;
    }
    if (json_get(j, "canvas")) {
        End e = { .kind = END_CANVAS, .part = SPOTS };
        for (int i = 0; i < SPOTS; i++) if (!strcmp(json_str(j, "canvas", ""), spot_ids[i])) e.part = i;
        return e;
    }
    if (!json_get(j, "layer")) return (End){ .kind = END_ORIGIN };
    int k = number(j, "layer", -1, 1 << 30, -1);
    End e = { .kind = END_LAYER, .id = k >= 0 && k < c->layer.n ? c->layer.v[k].id : 0, .x = far_num(j, "x"), .y = far_num(j, "y"), .angle = remainder(json_num(j, "angle", 0), 360) };
    for (int i = 0; i < SPOTS; i++) if (!strcmp(json_str(j, "part", ""), spot_ids[i])) e.part = i + 1;
    return e;
}

/* How they are arranged. The guides still go by their numbers. */
static void read_tree(const Json *list, Canvas *c)
{
    VEC(Nested) in = { 0 };             /* the last one of each depth */
    json_each(j, list) {
        Nested n = { .kind = NEST_GROUP };
        int l = number(j, "layer", -1, 1 << 30, -1), depth = number(j, "depth", 0, 1 << 30, 0);
        if (json_get(j, "layer")) { n.kind = NEST_LAYER; n.id = l >= 0 && l < c->layer.n ? c->layer.v[l].id : 0; }
        else if (json_get(j, "guide")) { n.kind = NEST_GUIDE; n.id = (u32)number(j, "guide", 0, INT_MAX, 0); }
        else {
            Group g = { .id = doc_new_id(), .hidden = json_bool(j, "hidden", false), .locked = json_bool(j, "locked", false), .folded = json_bool(j, "folded", false) };
            str_copy(g.name, sizeof g.name, json_str(j, "group", ""));
            n.id = g.id;
            vec_push(&c->group, g);
        }
        in.n = imin(in.n, depth);
        while (in.n && in.v[in.n - 1].kind != NEST_GROUP && (in.v[in.n - 1].kind != NEST_LAYER || n.kind != NEST_GUIDE)) in.n--;
        n.up = in.n ? in.v[in.n - 1].id : 0;
        vec_push(&in, n);
        if (n.id) vec_push(&c->tree, n);
    }
    vec_free(&in);
}

/* Once the layers are there: what ties guides and layers. What is not true, or of something that
   is not there, is left out: with it nothing could be moved. */
static void read_ties(const Json *cj, Canvas *c, double aspect)
{
    for (int i = 0; i < c->guide.n; i++) {
        int k = (int)c->guide.v[i].layer - 1;
        c->guide.v[i].layer = k >= 0 && k < c->layer.n ? c->layer.v[k].id : 0;
    }
    json_each(j, json_get(cj, "relations")) {
        Relation r = { .kind = REL_KINDS, .id = doc_new_id(), .a = read_end(json_get(j, "from"), c), .b = read_end(json_get(j, "to"), c), .value = json_num(j, "value", NAN) };
        for (int i = 0; i < REL_KINDS; i++) if (!strcmp(json_str(j, "kind", ""), relation_ids[i])) r.kind = (RelationKind)i;
        for (int i = 0; i < ALONG_KINDS; i++) if (!strcmp(json_str(j, "along", ""), alongs[i])) r.along = (Along)i;
        double now, value = r.value;
        RelationKind kind = r.kind;
        if (!relation_tidy(c, aspect, &r) || r.kind != kind) continue;
        r.inside = json_bool(j, "inside", r.inside);
        r.away = json_num(j, "away", 0);
        if (!isfinite(r.away) || fabs(r.away) > 1e6) r.away = 0;
        if (isfinite(value) && (!relation_measure(c, aspect, &r, &now) || fabs(now - value) > .01)) continue;
        vec_push(&c->relation, r);
    }
    read_tree(json_get(cj, "tree"), c);
    /* and their numbers become those of this session, all at once */
    u32 *id = mem_alloc((size_t)(c->guide.n + 1) * sizeof *id);
    for (int i = 0; i < c->guide.n; i++) id[i] = doc_new_id();
#define RENAME(v) do { int at = canvas_find_guide(c, (v)); (v) = at < 0 ? 0 : id[at]; } while (0)
    for (int k = 0; k < c->relation.n; k++) for (int q = 0; q < 2; q++) {
        End *e = q ? &c->relation.v[k].b : &c->relation.v[k].a;
        if (e->kind == END_GUIDE) RENAME(e->id);
    }
    for (int k = 0; k < c->layer.n; k++) if (c->layer.v[k].live.axis) RENAME(c->layer.v[k].live.axis);
    for (int k = c->tree.n - 1; k >= 0; k--) if (c->tree.v[k].kind == NEST_GUIDE) { RENAME(c->tree.v[k].id); if (!c->tree.v[k].id) vec_remove(&c->tree, k); }
#undef RENAME
    for (int i = 0; i < c->guide.n; i++) c->guide.v[i].id = id[i];
    mem_free(id);
    nest_arrange(c);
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
    a.origin = read_origin(json_get(j, "origin"));
    a.fx = effects_read(json_get(j, "effects"));
    a.follow = (u32)number(j, "follows", -1, 1 << 30, -1) + 1;      /* its place, until all are read */
    a.marks = read_refs(j);
    a.angle = json_num(j, "angle", 0);
    if (!(fabs(a.angle) <= 45)) a.angle = 0;
    a.rest[0] = fmin(1, fmax(-1, json_num(j, "restX", 0)));
    a.rest[1] = fmin(1, fmax(-1, json_num(j, "restY", 0)));
    const Json *v = json_get(j, "shows");
    if (v) {
        a.live = (Live){ .of = (u32)number(v, "layer", -1, 1 << 30, -1) + 1, .axis = (u32)number(v, "guide", 0, INT_MAX, 0), .flip = json_bool(v, "mirror", false), .size = fmin(100, fmax(.01, json_num(v, "size", 1))),
                         .angle = far_num(v, "angle"), .x = far_num(v, "x"), .y = far_num(v, "y"), .px = far_num(v, "aroundX"), .py = far_num(v, "aroundY") };
    }
    a.twins = a.origin && a.origin->kind == ORIGIN_TEXT ? (u32)number(j, "sameText", 0, INT_MAX, 0) : 0;
    bool whole = read_mask(json_get(j, "mask"), l->m, c, &a);
    const Json *ink = json_get(j, "strokes");
    if (ink && !a.origin && !a.live.of) {
        double from = json_num(ink, "place", -1), size = json_num(ink, "size", 0), length = json_num(ink, "length", 0), crc = json_num(ink, "crc", 0);
        if (from >= 0 && from < 1e15 && size > 0 && size < 1e15 && length > 0 && length < 1e10 && crc >= 0 && crc < 4294967296.) vec_push(&l->painted, ((Painted){ a.store, (u64)from, (u64)size, (u64)length, (u32)crc }));
    }
    vec_push(&c->layer, a);
    if (!whole) return false;
    for (u32 i = 0; i < count; i++) l->v[(*n)++] = (Want){ a.store, table + (first + i) * sizeof(Entry) };
    return true;
}

static void name_guide(const Json *j, Guide *g)
{
    g->id = (u32)number(j, "id", 0, INT_MAX, 0);
    g->layer = (u32)number(j, "layer", -1, 1 << 30, -1) + 1;        /* its place, until all are read */
    str_copy(g->name, sizeof g->name, json_str(j, "name", ""));
    if (!parse_hex_color(json_str(j, "color", ""), &g->color)) g->color = 0;
    g->hidden = json_bool(j, "hidden", false);
    g->locked = json_bool(j, "locked", false);
}

static Guide read_curve(const Json *j)
{
    CurveKind kind = CURVE_KINDS;
    const Json *list = json_get(j, "points");
    int n = 0, at = 0;
    for (int i = 0; i < CURVE_KINDS; i++) if (!strcmp(json_str(j, "kind", ""), curve_ids[i])) kind = (CurveKind)i;
    json_each(v, list) n++;
    double (*pt)[2] = mem_alloc((size_t)(n / 2 + 1) * sizeof *pt);
    json_each(v, list) { pt[at / 2][at & 1] = v->type == JSON_NUM ? v->num : 0; at++; }
    Guide g = { .shape = GUIDE_CURVE, .curve = curve_new(kind, json_bool(j, "closed", false), pt, n / 2) };
    mem_free(pt);
    return g;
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
        c->marks = read_refs(cj);
        json_each(g, json_get(cj, "guides")) {
            bool up = json_bool(g, "vertical", false);
            double at = json_num(g, "at", 0), along = json_num(g, "along", (up ? h : w) / 2.);
            Guide a = guide_line(up ? at : along, up ? along : at, up ? 90 : 0);
            name_guide(g, &a);
            if (guide_tidy(&a)) vec_push(&c->guide, a);
        }
        json_each(g, json_get(cj, "freeGuides")) {
            Guide a = { .shape = json_get(g, "radius") ? GUIDE_ARC : GUIDE_LINE, .x = json_num(g, "x", 0), .y = json_num(g, "y", 0), .angle = json_num(g, "angle", 0),
                        .length = fmax(0, json_num(g, "length", 0)), .radius = json_num(g, "radius", 0), .sweep = json_num(g, "sweep", 360) };
            name_guide(g, &a);
            if (guide_tidy(&a)) vec_push(&c->guide, a);
        }
        json_each(g, json_get(cj, "curves")) { Guide a = read_curve(g); name_guide(g, &a); if (guide_tidy(&a)) vec_push(&c->guide, a); else guide_leave(&a); }
        json_each(lj, json_get(cj, "layers")) if (ok) ok = *n + number(lj, "blocks", 0, 1 << 30, 0) <= (int)entries && read_layer(lj, c, table, entries, l, n);
        if (!ok || !c->layer.n) { ok = false; break; }
        c->active = number(cj, "activeLayer", 0, c->layer.n - 1, 0);
    }
    if (ok && p->canvas.n) { p->active = number(j, "activeCanvas", 0, p->canvas.n - 1, 0); return p; }
    project_free(p);
    return NULL;
}

/* The part of the file that is the project itself. */
static bool project_part(const FsMap *file, FsMap *m)
{
    *m = *file;
    if (m->n < 4 || memcmp(m->p, "PK\3\4", 4)) return true;
    ZipList list = { 0 };
    const u8 *p = NULL;
    if (zip_list(file, &list))
        for (int i = 0; i < list.n; i++)
            if (!strcmp(list.v[i].name, INNER) && !list.v[i].deflated && (p = zip_data(file, &list.v[i])) != NULL) { *m = (FsMap){ p, list.v[i].size }; break; }
    vec_free(&list);
    return p != NULL;
}

static bool read_tail(const FsMap *m, Tail *t, const char **why)
{
    *why = "file.error.broken";
    if (m->n < 8 + sizeof *t || memcmp(m->p, HEAD, 8)) return false;
    memcpy(t, m->p + m->n - sizeof *t, sizeof *t);
    u64 end = m->n - sizeof *t;
    if (memcmp(t->mark, TAIL, 8)) return false;
    if (t->version > VERSION) { *why = "file.error.newer"; return false; }
    return t->index <= end && t->index_size <= end - t->index && t->table <= t->index && t->entries < 1 << 28
        && (u64)t->entries * sizeof(Entry) <= t->index - t->table && crc32_add(0, m->p + t->index, t->index_size) == t->index_crc;
}

static void read_resources(const Json *j, Project *p, const char *path, bool zip)
{
    char folder[1024], s[2048];
    str_copy(folder, sizeof folder, path);
    char *cut = strrchr(folder, '\\');
    if (cut) *cut = 0;
    json_each(r, json_get(j, "resources")) {
        const char *at_ = json_str(r, "path", ""), *name = json_str(r, "name", "");
        if (!*at_ || !*name || strpbrk(name, "\\/:|")) continue;
        /* only what stays in its folder is relative */
        if (!fs_path_is_safe(at_)) str_copy(s, sizeof s, at_);
        else snprintf(s, sizeof s, zip ? "%s|%s" : "%s\\%s", zip ? path : folder, at_);
        if (!zip) for (char *c = s; *c && *c != '|'; c++) if (*c == '/') *c = '\\';
        project_add_resource(p, s, name);
        p->res.v[p->res.n - 1].by_itself = json_bool(r, "byItself", false);
    }
}

Project *project_load(const char *path, const char **why)
{
    FsMap file, m;
    Tail t;
    Project *p = NULL;
    *why = "file.error.read";
    if (!fs_map(path, &file)) return NULL;
    *why = "file.error.broken";
    if (project_part(&file, &m) && read_tail(&m, &t, why)) {
        JsonDoc d;
        Load l = { .m = &m, .v = mem_alloc((t.entries + 1) * sizeof(Want)) };
        int n = 0;
        if (json_parse(&d, (const char *)m.p + t.index, t.index_size)) {
            p = read_index(d.root, m.p + t.table, t.entries, &l, &n);
            if (p) {
                double a = json_num(d.root, "pixelAspect", 1);
                p->aspect = a >= .1 && a <= 10 ? a : 1;
                for (int i = 0; i < MEDIA_COUNT; i++) if (!strcmp(json_str(d.root, "media", ""), media_ids[i])) p->media = (Media)i;
                read_resources(d.root, p, path, m.p != file.p);
                read_links(p);
                int at = 0;
                json_each(cj, json_get(d.root, "canvases")) if (at < p->canvas.n) read_ties(cj, p->canvas.v[at++], p->aspect);
                rules_read(d.root, p);
            }
            json_free(&d);
        }
        if (p) jobs_for(n, unpack, &l);
        if (p && !l.bad) jobs_for(l.painted.n, repaint, &l);
        if (p && l.bad) { project_free(p); p = NULL; }
        vec_free(&l.painted);
        for (int i = 0; p && i < p->canvas.n; i++) { live_place(p->canvas.v[i], p->aspect); canvas_dress(p->canvas.v[i]); }
        mem_free(l.v);
    }
    fs_unmap(&file);
    return p;
}

bool project_peek(const char *path, Peek *o)
{
    FsMap file, m;
    Tail t;
    JsonDoc d;
    const char *why;
    memset(o, 0, sizeof *o);
    if (!fs_map(path, &file)) return false;
    bool ok = project_part(&file, &m) && read_tail(&m, &t, &why) && json_parse(&d, (const char *)m.p + t.index, t.index_size);
    if (ok) {
        const Json *j = d.root, *list = json_get(j, "canvases"), *c = list ? list->child : NULL;
        int active = (int)json_num(j, "activeCanvas", 0);
        o->canvases = list ? list->count : 0;
        while (c && c->next && active-- > 0) c = c->next;
        o->w = number(c, "width", 1, CANVAS_MOST, 1);
        o->h = number(c, "height", 1, CANVAS_MOST, 1);
        o->aspect = fmin(10, fmax(.1, json_num(j, "pixelAspect", 1)));
        for (int i = 0; i < CM_COUNT; i++) if (!strcmp(json_str(j, "mode", ""), color_mode_ids[i])) o->mode = (ColorMode)i;
        str_copy(o->name, sizeof o->name, json_str(j, "name", ""));
        double v[4] = { 0 };
        int n = 0;
        json_each(k, json_get(j, "preview")) if (n < 4) v[n++] = k->num;
        if (v[0] >= 1 && v[1] >= 1 && v[0] <= PREVIEW && v[1] <= PREVIEW && v[2] >= 0 && v[3] > 0 && v[2] + v[3] <= (double)m.n) {
            size_t size = (size_t)v[0] * (size_t)v[1] * 4;
            o->px = mem_alloc(size);
            o->pw = (int)v[0];
            o->ph = (int)v[1];
            if (!inflate_exact((u8 *)o->px, size, m.p + (u64)v[2], (size_t)v[3])) { mem_free(o->px); o->px = NULL; }
        }
        json_free(&d);
    }
    fs_unmap(&file);
    return ok;
}
