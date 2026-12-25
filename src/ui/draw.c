/* From calls to commands. */
#include "core/str.h"
#include "platform/resource.h"
#include "ui/ui_internal.h"
#include "gfx/svg.h"

static CmdVec *out;
static Rect clips[24];
static int nclips;

void draw_begin(CmdVec *list, Rect clip)
{
    out = list;
    nclips = 1;
    clips[0] = rect_and(clip, ui_window());
}

Rect clip_now(void) { return clips[nclips - 1]; }

void clip_push(Rect r)
{
    if (nclips == COUNT(clips)) return;
    clips[nclips] = rect_and(clips[nclips - 1], rect_round(r));
    nclips++;
}

void clip_pop(void) { if (nclips > 1) nclips--; }

/* What cannot be seen never becomes a command. */
static Cmd *emit(CmdKind kind, Rect r)
{
    static Cmd nowhere;
    Rect c = clip_now();
    if (rect_empty(rect_and(r, c))) return &nowhere;
    vec_push(out, ((Cmd){ .r = r, .clip = c, .kind = kind }));
    return &out->v[out->n - 1];
}

void draw_gradient(Rect r, float radius, u32 tl, u32 tr, u32 bl, u32 br)
{
    if (!((tl | tr | bl | br) >> 24)) return;
    Cmd *c = emit(CMD_RECT, r);
    c->radius = radius;
    c->color[0] = tl; c->color[1] = tr; c->color[2] = bl; c->color[3] = br;
}

void draw_rect(Rect r, float radius, u32 k) { draw_gradient(r, radius, k, k, k, k); }

void draw_shadow(Rect box, float radius, float blur)
{
    Cmd *c = emit(CMD_SHADOW, rect_inset(box, -blur));
    c->radius = radius;
    c->a = blur;
    c->color[0] = theme.shadow;
}

void draw_arc(float cx, float cy, float radius, float thick, float from, float length, u32 color)
{
    if (length <= 0) return;
    Cmd *c = emit(CMD_ARC, (Rect){ cx - radius, cy - radius, cx + radius, cy + radius });
    c->radius = thick;
    c->a = from;
    c->b = length;
    c->color[0] = color;
}

void draw_hue_ring(float cx, float cy, float radius, float thick)
{
    emit(CMD_HUE_RING, (Rect){ cx - radius, cy - radius, cx + radius, cy + radius })->radius = thick;
}

void draw_line(float x0, float y0, float x1, float y1, float thick, u32 color)
{
    float m = thick / 2 + 1;
    Cmd *c = emit(CMD_LINE, (Rect){ fmin2(x0, x1) - m, fmin2(y0, y1) - m, fmax2(x0, x1) + m, fmax2(y0, y1) + m });
    c->uv = (Rect){ x0, y0, x1, y1 };
    c->radius = thick;
    c->color[0] = color;
}

void draw_checker(Rect r, float cell)
{
    Cmd *c = emit(CMD_CHECKER, r);
    c->a = fmax2(1, cell);
    c->color[0] = theme.checker_a;
    c->color[1] = theme.checker_b;
}

void draw_image(Rect r, Rect uv, u32 tex, u32 rev, bool hard)
{
    Cmd *c = emit(CMD_IMAGE, r);
    c->uv = uv;
    c->tex = tex;
    c->rev = rev;
    c->a = hard;
}

static Cmd *turned(CmdKind kind, Turned t, float m)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < 4; i++) {
        float px = i & 1 ? t.w + m : -m, py = i & 2 ? t.h + m : -m, x = t.x + px * t.c - py * t.s, y = t.y + px * t.s + py * t.c;
        x0 = fmin2(x0, x); y0 = fmin2(y0, y); x1 = fmax2(x1, x); y1 = fmax2(y1, y);
    }
    Cmd *c = emit(kind, (Rect){ x0, y0, x1, y1 });
    c->uv = (Rect){ t.x, t.y, t.w, t.h };
    c->radius = t.c;
    c->b = t.s;
    return c;
}

void draw_turned_image(Turned t, float u, float v, u32 tex, u32 rev, bool hard, int soft, int edge)
{
    Cmd *c = turned(CMD_TURNED_IMAGE, t, 1);
    c->color[1] = (u32)edge;
    c->part[0] = u;
    c->part[1] = v;
    c->tex = tex;
    c->rev = rev;
    c->a = hard;
    c->color[0] = (u32)soft;
}

void draw_turned_rect(Turned t, u32 color) { if (color >> 24) turned(CMD_TURNED_FILL, t, 1)->color[0] = color; }

void draw_turned_checker(Turned t, float cell)
{
    Cmd *c = turned(CMD_TURNED_FILL, t, 1);
    c->a = fmax2(1, cell);
    c->color[0] = theme.checker_a;
    c->color[1] = theme.checker_b;
}

void draw_turned_shadow(Turned t, float blur)
{
    Cmd *c = turned(CMD_TURNED_SHADOW, t, blur + 1);
    c->a = blur;
    c->color[0] = theme.shadow;
}

static void mask(const AtlasItem *e, float x, float y, u32 color)
{
    Cmd *c = emit(CMD_MASK, rect(x, y, (float)e->w, (float)e->h));
    c->uv = rect((float)e->x, (float)e->y, (float)e->w, (float)e->h);
    c->color[0] = color;
}

float text_dp(FontKind kind, float size, const char *s) { return ceilf(text_width(kind, size * ui_scale(), s)); }

static float line(float x, float base, FontKind kind, float px, u32 color, const char *s, size_t n)
{
    TextRun run;
    const AtlasItem *e;
    float gx;
    text_begin(&run, kind, px, x, s, n);
    while (text_next(&run, &e, &gx)) if (e) mask(e, gx + (float)e->ox, base + (float)e->oy, color);
    return run.x - x;
}

float draw_text(Rect r, Align align, FontKind kind, float size, u32 color, const char *s)
{
    if (!s || !*s || rect_empty(r) || rect_empty(rect_and(r, clip_now()))) return 0;
    float px = size * ui_scale(), w = text_width(kind, px, s), room = rect_w(r);
    /* capitals of these fonts are seven tenths of the size */
    float base = floorf((r.y0 + r.y1) / 2 + px * .35f + .5f);
    if (w <= room + 1) {
        float x = align == ALIGN_LEFT ? r.x0 : align == ALIGN_RIGHT ? r.x1 - w : floorf((r.x0 + r.x1 - w) / 2);
        return line(x, base, kind, px, color, s, strlen(s));
    }
    float dots = text_width(kind, px, "\xE2\x80\xA6"), used = 0;
    const char *p = s;
    while (*p) {
        const char *q = p;
        utf8_next(&q);
        float t = text_width_n(kind, px, s, (size_t)(q - s));
        if (t + dots > room) break;
        used = t;
        p = q;
    }
    line(r.x0, base, kind, px, color, s, (size_t)(p - s));
    return used + line(r.x0 + used, base, kind, px, color, "\xE2\x80\xA6", 3);
}

void draw_sample(Rect r, const Font *f, u64 id, float size, u32 color, const char *s)
{
    if (rect_empty(rect_and(r, clip_now()))) return;
    float px = size * ui_scale();
    const AtlasItem *e = text_sample(f, id, px, s);
    if (!e->w || (float)e->w > rect_w(r)) return;
    clip_push(r);
    mask(e, r.x1 - (float)e->w, floorf((r.y0 + r.y1) / 2 + px * .35f + .5f) + (float)e->oy, color);
    clip_pop();
}

float draw_paragraph(Rect r, float size, u32 color, const char *s, bool draw)
{
    float px = size * ui_scale(), step = floorf(px * 1.45f + .5f), y = r.y0, room = rect_w(r);
    while (*s) {
        const char *fit = NULL, *p = s;
        while (*p && *p != '\n') {
            const char *q = p;
            u32 cp = utf8_next(&q);
            /* scripts without spaces may break anywhere */
            bool stop = !*q || *q == ' ' || *q == '\n' || cp >= 0x2E80;
            if (stop) {
                if (fit && text_width_n(FONT_REGULAR, px, s, (size_t)(q - s)) > room) break;
                fit = q;
            }
            p = q;
        }
        if (!fit) fit = p;
        if (*p == '\n' && fit < p) fit = p;
        if (draw) line(r.x0, floorf(y + step / 2 + px * .35f + .5f), FONT_REGULAR, px, color, s, (size_t)(fit - s));
        y += step;
        s = fit;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return y - r.y0;
}

void draw_icon(Rect r, const char *icon, float size, u32 color)
{
    if (!icon || !*icon) return;
    int px = imax(1, (int)dp(size));
    u64 key = 1ULL << 62 | (u64)str_hash(icon) << 16 | (u64)px;
    const AtlasItem *e = atlas_find(key);
    if (!e) {
        u8 *at;
        AtlasItem *made = atlas_add(key, px, px, &at);
        Mask m = { at, made->w, made->h, atlas_width() };
        if (*icon == 'M') {
            StrBuf b = { 0 };
            sb_printf(&b, "<svg viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#fff\" stroke-width=\"1.7\"><path d=\"%s\"/></svg>", icon);
            svg_mask(b.s, b.n, m, NULL);
            sb_free(&b);
        } else {
            char name[64];
            size_t n;
            snprintf(name, sizeof name, strcmp(icon, "logo") ? "ICON_%s" : "LOGO", icon);
            const char *svg = resource_get(name, &n);
            if (svg) svg_mask(svg, n, m, NULL);
        }
        e = made;
    }
    mask(e, floorf((r.x0 + r.x1 - (float)px) / 2 + .5f), floorf((r.y0 + r.y1 - (float)px) / 2 + .5f), color);
}
