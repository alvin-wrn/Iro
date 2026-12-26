/* SVG: each layer in its place, what is made of curves as curves and what is made of pixels as a
   picture, and so what a gradient colours. A blur is a filter, a mask is a mask and a change of colour is another colour; of a halo,
   which SVG cannot say, there is a picture under the drawing. */
#include "color/modes.h"
#include "core/base64.h"
#include "doc/compose.h"
#include "doc/enlarge.h"
#include "doc/fill.h"
#include "doc/shape.h"
#include "doc/transform.h"
#include "files/encoder.h"
#include "fx/fx.h"
#include "jobs/jobs.h"
#include "media/media.h"
#include "platform/fs.h"

#define FINE 3.                 /* how many pixels of a halo there are for each one of the canvas, when there is room */
#define ROOM 6e6

typedef struct { const Project *p; const Canvas *c; FsOut *f; StrBuf b; ExportNote note; int ids; bool bad; } Svg;

static void flush(Svg *s) { fs_out_add(s->f, s->b.s, s->b.n); s->b.n = 0; }

/* ---- pictures ---- */

typedef struct { Image im; const u8 *px; BandOut *out; } Bands;
static void one_band(int i, void *ctx)
{
    const Bands *b = ctx;
    encoder_png.band(&b->im, i, b->px + (size_t)i * BAND * (size_t)b->im.stride, imin(BAND, b->im.h - i * BAND), &b->out[i]);
}

/* As an <image> over that place of the canvas; what else it says goes in `with`. */
static void picture(Svg *s, const u8 *px, int w, int h, int channels, double x, double y, double wide, double high, const char *with)
{
    Bands b = { .im = { .w = w, .h = h, .bands = (h + BAND - 1) / BAND, .channels = channels, .alpha = channels == 4, .stride = w * channels, .dpi = 72, .dpi_x = 72 }, .px = px };
    StrBuf png = { 0 };
    b.out = mem_alloc((size_t)b.im.bands * sizeof *b.out);
    encoder_png.head(&b.im, &png);
    jobs_for(b.im.bands, one_band, &b);
    for (int i = 0; i < b.im.bands; i++) {
        encoder_png.placed(&b.im, i, 0, &b.out[i]);
        sb_add(&png, b.out[i].out.s, b.out[i].out.n);
        sb_free(&b.out[i].out);
    }
    encoder_png.tail(&b.im, 0, &png);
    char *text = base64_of(png.s, png.n);
    sb_printf(&s->b, "<image x=\"%.9g\" y=\"%.9g\" width=\"%.9g\" height=\"%.9g\" preserveAspectRatio=\"none\"%s href=\"data:image/png;base64,", x, y, wide, high, with);
    sb_puts(&s->b, text);
    sb_puts(&s->b, "\"/>\n");
    flush(s);
    mem_free(text);
    mem_free(b.out);
    mem_free(b.im.own);
    sb_free(&png);
}

typedef struct { const Svg *s; const Store *from; const Cover *mask; int box[4]; u8 *px; } Take;
static void take_row(int y, void *ctx)
{
    const Take *t = ctx;
    int w = t->box[2] - t->box[0], cy = t->box[1] + y, ty = (int)floor(cy / (double)TILE);
    u32 *row = mem_alloc((size_t)w * sizeof *row);
    for (int x = 0; x < w;) {
        int cx = t->box[0] + x, tx = (int)floor(cx / (double)TILE), in = cx - tx * TILE, n = imin(TILE - in, w - x), at = (cy - ty * TILE) * TILE + in;
        const Block *b = store_get(t->from, tx, ty);
        if (!b) memset(row + x, 0, (size_t)n * sizeof *row);
        else if (t->mask) cover_row(row + x, b->px + at, cover_tile(t->mask, tx, ty) + at, n);
        else memcpy(row + x, b->px + at, (size_t)n * sizeof *row);
        x += n;
    }
    color_mode_row(row, w, t->s->p->mode, t->s->p->print);
    u8 *o = t->px + (size_t)y * (size_t)w * 4;
    for (int x = 0; x < w; x++, o += 4) { u32 c = export_divide(row[x]); o[0] = (u8)(c >> 16); o[1] = (u8)(c >> 8); o[2] = (u8)c; o[3] = (u8)(c >> 24); }
    mem_free(row);
}

/* ---- how a layer joins with what is under it ---- */

static void named(Svg *s, const Layer *l)
{
    char *t = s->note.names;
    size_t n = strlen(t);
    if (n + strlen(l->name) + 6 < sizeof s->note.names) snprintf(t + n, sizeof s->note.names - n, "%s%s", n ? ", " : "", l->name);
    else if (n > 3 && strcmp(t + n - 3, "...")) snprintf(t + n, sizeof s->note.names - n, "...");
}

static const char *css(Svg *s, Blend b)
{
    static const char *const ids[BLEND_COUNT] = { "normal", "darken", "multiply", "color-burn", NULL, "lighten", "screen", "color-dodge", "plus-lighter",
        "overlay", "soft-light", "hard-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity" };
    if (ids[b]) return ids[b];
    s->note.blends++;
    return "multiply";                  /* the nearest there is */
}

static void joins(Svg *s, const Layer *l, Blend b, char out[96])
{
    int n = 0;
    out[0] = 0;
    if (l->opacity < 100) n = snprintf(out, 96, " opacity=\"%.2g\"", l->opacity / 100.);
    if (b != BLEND_NORMAL) snprintf(out + n, 96 - (size_t)n, " style=\"mix-blend-mode:%s\"", css(s, b));
}

/* Of a store that is k times bigger, with its corner at x, y; and first what goes under it. top: without it, only that. */
static void pixels(Svg *s, const Layer *l, const Store *from, const Cover *mask, Blend b, double k, int x, int y)
{
    char with[96];
    Take t = { s, from, mask, { 0 }, NULL };
    if (from->under) pixels(s, l, from->under, mask, from->under->how, k, x, y);
    if (!store_bounds(from, t.box)) return;
    if (k == 1) {                       /* nobody would see the rest */
        t.box[0] = imax(t.box[0], 0); t.box[1] = imax(t.box[1], 0); t.box[2] = imin(t.box[2], s->c->w); t.box[3] = imin(t.box[3], s->c->h);
        if (t.box[0] >= t.box[2] || t.box[1] >= t.box[3]) return;
    }
    int w = t.box[2] - t.box[0], h = t.box[3] - t.box[1];
    t.px = malloc((size_t)w * (size_t)h * 4);
    if (!t.px) { s->bad = true; return; }
    jobs_for(h, take_row, &t);
    joins(s, l, b, with);
    picture(s, t.px, w, h, 4, (t.box[0] + x) / k, (t.box[1] + y) / k, w / k, h / k, with);
    free(t.px);
}

/* ---- curves ---- */

static void number(StrBuf *b, double v)
{
    char t[40];
    int n = snprintf(t, sizeof t, "%.4f", v);
    while (n && t[n - 1] == '0') n--;
    if (n && t[n - 1] == '.') n--;
    t[n] = 0;
    sb_puts(b, !strcmp(t, "-0") ? "0" : t);
}

static void points(StrBuf *b, char kind, const Pt *p, int n)
{
    sb_add(b, &kind, 1);
    for (int i = 0; i < n; i++) { if (i) sb_puts(b, " "); number(b, p[i].x); sb_puts(b, " "); number(b, p[i].y); }
}

static void path_d(StrBuf *b, const Path *p)
{
    for (int i = 0; i < p->piece.n; i++) {
        const PathPiece *q = &p->piece.v[i];
        if (q->kind == 'Z') sb_puts(b, "Z"); else points(b, q->kind, q->kind == 'C' ? q->p : &q->p[2], q->kind == 'C' ? 3 : 1);
    }
}

/* That colour after the effects of a layer that only change colours, and as the mode shows it. */
static u32 dressed(const Svg *s, const Effects *fx, u32 color)
{
    if (fx) {
        Effects *e = effects_new(fx);
        int n = 0;
        for (int i = 0; i < e->n; i++) if (e->v[i].kind == FX_COLOR || e->v[i].kind == FX_LEVELS || e->v[i].kind == FX_FILL) e->v[n++] = e->v[i];
        e->n = n;
        if (effects_work(e)) {
            Store *one = store_new(0, 0, 1, 1);
            if ((one->at[0] = block_new()) != NULL) {
                one->at[0]->px[0] = color | 0xFF000000u;
                Store *to = fx_render(one, e, 1, 1, NULL);
                const Block *b = to ? store_get(to, 0, 0) : NULL;
                if (b) color = b->px[0];
                store_free(to);
            }
            store_free(one);
        }
        effects_free(e);
    }
    return color_mode_one(color | 0xFF000000u, s->p->mode, s->p->print);
}

static bool drawing(Svg *s, const Origin *o, const double m[static 9], const Effects *fx)
{
    StrBuf *b = &s->b;
    Path p = { .keep = true };
    path_reset(&p, .05f);
    if (o->kind == ORIGIN_TEXT) {
        bool ok = letters_outline(s->p, o, m, &p);
        if (ok) { sb_puts(b, "<path d=\""); path_d(b, &p); sb_printf(b, "\" fill=\"#%06x\"/>\n", (unsigned)(dressed(s, fx, o->color) & 0xFFFFFF)); }
        path_free(&p);
        return ok;
    }
    bool line = o->line > 0 && o->ink >> 24, full = o->color >> 24;
    if (affine_bends(m)) {              /* there is no such matrix: as it is seen */
        for (int k = 0; k < 2; k++) {
            float tol = (float)(.02 / fmax(fmax(hypot(m[0], m[3]), hypot(m[1], m[4])), 1e-9));
            path_reset(&p, tol);
            if (k) shape_lined(o, tol, &p); else shape_filled(o, tol, &p);
            if (!p.pt.n) continue;
            sb_puts(b, "<path d=\"");
            for (int i = 0; i < p.sub.n; i++) {
                for (int q = 0; q < p.sub.v[i].n; q++) {
                    double x = 0, y = 0;
                    const Pt *at = &p.pt.v[p.sub.v[i].first + q];
                    affine_at(m, at->x, at->y, &x, &y);
                    points(b, q ? 'L' : 'M', &(Pt){ (float)x, (float)y }, 1);
                }
                sb_puts(b, "Z");
            }
            sb_printf(b, "\" fill=\"#%06x\"/>\n", (unsigned)(dressed(s, fx, k ? o->ink : o->color) & 0xFFFFFF));
        }
        path_free(&p);
        return true;
    }
    path_free(&p);
    Form *f = shape_rounded(origin_shape(o), o->round);
    sb_puts(b, "<path");
    if (m[0] != 1 || m[1] || m[2] || m[3] || m[4] != 1 || m[5]) sb_printf(b, " transform=\"matrix(%.9g %.9g %.9g %.9g %.9g %.9g)\"", m[0], m[3], m[1], m[4], m[2], m[5]);
    sb_puts(b, " d=\"");
    form_write(f, b);
    if (full) sb_printf(b, "\" fill=\"#%06x\"", (unsigned)(dressed(s, fx, o->color) & 0xFFFFFF)); else sb_puts(b, "\" fill=\"none\"");
    if (line) sb_printf(b, " stroke=\"#%06x\" stroke-width=\"%.7g\" stroke-linecap=\"%s\" stroke-linejoin=\"%s\"", (unsigned)(dressed(s, fx, o->ink) & 0xFFFFFF), o->line, cap_ids[o->cap], join_ids[o->join]);
    sb_puts(b, "/>\n");
    form_free(f);
    return true;
}

/* ---- a layer ---- */

static void escaped(StrBuf *b, const char *t)
{
    for (; *t; t++) {
        if (*t == '<') sb_puts(b, "&lt;"); else if (*t == '&') sb_puts(b, "&amp;"); else if (*t == '"') sb_puts(b, "&quot;");
        else if ((u8)*t >= 32) sb_add(b, t, 1);
    }
}

static void mask_of(Svg *s, const Cover *m, int id)
{
    int w = s->c->w, h = s->c->h;
    u8 *px = malloc((size_t)w * (size_t)h);
    if (!px) { s->bad = true; return; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x += TILE) memcpy(px + (size_t)y * (size_t)w + x, cover_tile(m, x / TILE, y / TILE) + y % TILE * TILE, (size_t)imin(TILE, w - x));
    sb_printf(&s->b, "<mask id=\"m%d\" maskUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"%d\" height=\"%d\">", id, w, h);
    picture(s, px, w, h, 1, 0, 0, w, h, "");
    sb_puts(&s->b, "</mask>\n");
    free(px);
}

static void layer(Svg *s, const Layer *l)
{
    double m[9], sigma = 0;
    const Origin *o = enlarge_origin(s->c, l, m);
    const Effects *fx = l->shown && effects_work(l->fx) ? l->fx : NULL;
    const Cover *mask = layer_mask(l);
    int halos = 0, inside = 0, blurs = 0, colors = 0, box[4];
    if (!store_bounds(layer_seen(l), box) && !layer_seen(l)->under) return;
    for (int i = 0; fx && i < fx->n; i++) {
        if (fx->v[i].off) continue;
        if (fx->v[i].kind == FX_HALO) { halos++; inside += fx->v[i].v[HALO_INSIDE] != 0; }
        else if (fx->v[i].kind == FX_BLUR) { blurs++; sigma = hypot(sigma, fx->v[i].v[BLUR_RADIUS]); }      /* one after another are a bigger one */
        else if (fx->v[i].kind == FX_FILL && (FillShape)fx->v[i].v[FILL_SHAPE] != FILL_SOLID) inside++;       /* it goes over the drawing, and not under it */
        else colors++;
    }
    sb_puts(&s->b, "<g data-name=\"");
    escaped(&s->b, l->name);
    sb_puts(&s->b, "\">\n");
    bool touched = o && o->touches, two = o && o->kind == ORIGIN_SHAPE && o->line > 0 && o->color >> 24;
    bool curves = o && !touched && !inside && !(halos && blurs) && !(blurs && colors && two), done = false;
    if ((o && (!curves || halos)) || (!o && enlarge_can(s->c, l))) {      /* its effects as pixels, finer than those of the canvas */
        double room = 1;
        for (int i = 0; i < 2; i++) room *= fmax(1, box[i + 2] - box[i]);
        double k = fmin(FINE, fmax(1, floor(sqrt(ROOM / room) * 4) / 4));
        int x = 0, y = 0;
        Store *big = enlarge_layer(s->p, s->c, l, k, &x, &y);
        if (big) {
            Cover *grown = NULL;
            if (mask) { const double to[9] = { k, 0, -x, 0, k, -y }; grown = cover_move(mask, to, true, big->w, big->h); }
            pixels(s, l, big, grown, l->blend, k, x, y);
            cover_free(grown);
            store_free(big);
            done = true;
        }
    }
    if (curves) {
        char with[96];
        int id = ++s->ids;
        if (mask) mask_of(s, mask, id);
        size_t was = s->b.n;
        joins(s, l, l->blend, with);
        if (blurs) {
            double far_ = 4 * sigma + 2;
            int at[4];
            if (!store_bounds(l->store, at)) memcpy(at, box, sizeof at);
            sb_printf(&s->b, "<filter id=\"f%d\" filterUnits=\"userSpaceOnUse\" color-interpolation-filters=\"sRGB\" x=\"%.7g\" y=\"%.7g\" width=\"%.7g\" height=\"%.7g\"><feGaussianBlur stdDeviation=\"%.7g\"/></filter>\n",
                id, at[0] - far_, at[1] - far_, at[2] - at[0] + 2 * far_, at[3] - at[1] + 2 * far_, sigma);
        }
        sb_printf(&s->b, "<g%s", with);
        if (mask) sb_printf(&s->b, " mask=\"url(#m%d)\"", id);
        sb_puts(&s->b, ">");
        if (blurs) sb_printf(&s->b, "<g filter=\"url(#f%d)\">", id);
        bool ok = drawing(s, o, m, fx);
        if (ok) { sb_puts(&s->b, blurs ? "</g></g>\n" : "</g>\n"); s->note.vectors++; s->note.halos += halos > 0; }
        else s->b.n = was;              /* its font is not here */
        done |= ok;
    } else if (done) s->note.pixels++;
    if (!done) { pixels(s, l, layer_seen(l), mask, l->blend, 1, 0, 0); s->note.pixels++; }
    if (o && done && (!curves || halos)) named(s, l);
    sb_puts(&s->b, "</g>\n");
    flush(s);
}

/* What only black and white can give is one picture: each layer by itself would be another thing. */
static void flat(Svg *s)
{
    const Canvas *c = s->c;
    u8 *px = malloc((size_t)c->w * (size_t)c->h * 4);
    u32 *tile = malloc(TILE * TILE * sizeof *tile);
    if (!px || !tile) s->bad = true;
    else {
        for (int i = 0; i < c->tw * c->th; i++) {
            int x0 = i % c->tw * TILE, y0 = i / c->tw * TILE, w = imin(TILE, c->w - x0), h = imin(TILE, c->h - y0);
            compose_box(c, i % c->tw, i / c->tw, (int[4]){ 0, 0, TILE, h }, tile, true, s->p->mode, s->p->print);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                u32 v = export_divide(tile[y * TILE + x]);
                u8 *o = px + ((size_t)(y0 + y) * (size_t)c->w + (size_t)(x0 + x)) * 4;
                o[0] = (u8)(v >> 16); o[1] = (u8)(v >> 8); o[2] = (u8)v; o[3] = (u8)(v >> 24);
            }
        }
        picture(s, px, c->w, c->h, 4, 0, 0, c->w, c->h, "");
        s->note.pixels++;
    }
    free(px);
    free(tile);
}

const char *export_svg(const Project *p, const Canvas *c, const ExportOptions *o, const char *path)
{
    Svg s = { .p = p, .c = c, .f = fs_out_open(path) };
    if (!s.f) return "export.error.write";
    if (p->mode == CM_CMYK) print_prepare(p->print);
    double k = p->aspect > 0 ? p->aspect : 1;
    const int whole[4] = { 0, 0, c->w, c->h }, *at = o->box[2] > o->box[0] && o->box[3] > o->box[1] ? o->box : whole;
    sb_printf(&s.b, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%.9g\" height=\"%d\" viewBox=\"%.9g %d %.9g %d\">\n<title>", (at[2] - at[0]) * k, at[3] - at[1], at[0] * k, at[1], (at[2] - at[0]) * k, at[3] - at[1]);
    escaped(&s.b, c->name);
    sb_puts(&s.b, "</title>\n");
    if (k != 1) sb_printf(&s.b, "<g transform=\"scale(%.9g 1)\">\n", k);
    if (p->mode == CM_BITMAP) flat(&s);
    else {
        if (c->paper) sb_printf(&s.b, "<rect width=\"%d\" height=\"%d\" fill=\"#%06x\"/>\n", c->w, c->h, (unsigned)(color_mode_one(c->paper, p->mode, p->print) & 0xFFFFFF));
        else if (!o->alpha) sb_printf(&s.b, "<rect width=\"%d\" height=\"%d\" fill=\"#ffffff\"/>\n", c->w, c->h);
        for (int i = 0; i < c->layer.n; i++) if (!layer_unseen(&c->layer.v[i]) && c->layer.v[i].opacity > 0) layer(&s, &c->layer.v[i]);
    }
    sb_puts(&s.b, k != 1 ? "</g>\n</svg>\n" : "</svg>\n");
    flush(&s);
    sb_free(&s.b);
    if (o->note) { o->note->vectors += s.note.vectors; o->note->pixels += s.note.pixels; o->note->halos += s.note.halos; o->note->blends += s.note.blends; if (!o->note->names[0]) str_copy(o->note->names, sizeof o->note->names, s.note.names); }
    if (!fs_out_close(s.f, !s.bad)) return s.bad ? "export.error.memory" : "export.error.write";
    return NULL;
}
