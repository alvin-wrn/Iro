#include "gfx/text.h"
#include "core/str.h"
#include "gfx/font.h"
#include "gfx/raster.h"
#include "platform/win.h"

/* The first of each list is the face of the program; the rest are asked, in
   order, for the letters it does not have, and opened only then. */
typedef struct { const char *file; int face; bool tried; Font *font; } Face;

static Face regular[] = {
    { "segoeui.ttf", 0 }, { "arial.ttf", 0 }, { "YuGothM.ttc", 0 }, { "msyh.ttc", 0 }, { "malgun.ttf", 0 },
    { "msgothic.ttc", 0 }, { "LeelawUI.ttf", 0 }, { "Nirmala.ttc", 0 }, { "Nirmala.ttf", 0 }, { "seguisym.ttf", 0 },
};
static Face strong[] = {
    { "seguisb.ttf", 0 }, { "arialbd.ttf", 0 }, { "YuGothB.ttc", 0 }, { "msyhbd.ttc", 0 }, { "malgunbd.ttf", 0 },
    { "msgothic.ttc", 0 }, { "LeelaUIb.ttf", 0 }, { "Nirmala.ttc", 1 }, { "NirmalaB.ttf", 0 }, { "seguisym.ttf", 0 },
};
/* for programs: every letter is as wide as the others */
static Face mono[] = {
    { "consola.ttf", 0 }, { "cour.ttf", 0 }, { "segoeui.ttf", 0 }, { "YuGothM.ttc", 0 }, { "msyh.ttc", 0 }, { "malgun.ttf", 0 },
    { "msgothic.ttc", 0 }, { "LeelawUI.ttf", 0 }, { "Nirmala.ttc", 0 }, { "seguisym.ttf", 0 },
};
#define FACES COUNT(regular)

static Font *face(FontKind kind, int i)
{
    Face *f = &(kind == FONT_MONO ? mono : kind == FONT_STRONG ? strong : regular)[i];
    if (!f->tried) {
        wchar_t dir[MAX_PATH];
        StrBuf b = { 0 };
        f->tried = true;
        GetWindowsDirectoryW(dir, MAX_PATH);
        char *d = wide_to_utf8(dir);
        sb_printf(&b, "%s\\Fonts\\%s", d, f->file);
        f->font = font_open(b.s, f->face);
        mem_free(d);
        sb_free(&b);
    }
    return f->font;
}

typedef struct { u8 font; u16 glyph; float advance; } Found;

/* Looking a letter up costs a search in the font; the common ones are remembered. */
static Found lookup(FontKind kind, u32 cp)
{
    static Found cache[FONT_KINDS][1024];
    static u8 known[FONT_KINDS][1024];
    if (cp < 1024 && known[kind][cp]) return cache[kind][cp];
    Found r = { 0, 0, 0 };
    for (int i = 0; i < FACES; i++) {
        Font *f = face(kind, i);
        int g = f ? font_glyph(f, cp) : 0;
        if (g) { r.font = (u8)i; r.glyph = (u16)g; break; }
    }
    Font *f = face(kind, r.font);
    if (f) r.advance = (float)font_advance(f, r.glyph) * font_scale(f, 1);
    if (cp < 1024) { cache[kind][cp] = r; known[kind][cp] = 1; }
    return r;
}

static const AtlasItem *drawn(FontKind kind, Found l, float px, int sub)
{
    u64 key = 1ULL << 63 | (u64)kind << 48 | (u64)l.font << 40 | (u64)l.glyph << 20 | (u64)(u32)(px * 8 + .5f) << 4 | (u64)sub;
    const AtlasItem *e = atlas_find(key);
    if (e) return e;
    Font *f = face(kind, l.font);
    if (!f) return NULL;
    float s = font_scale(f, px), box[4], shift = (float)sub / 4;
    Path p = { 0 };
    u8 *out;
    path_reset(&p, .08f / s);
    AtlasItem *it;
    if (font_outline(f, l.glyph, &p, box)) {
        int x0 = (int)floorf(box[0] * s + shift), x1 = (int)ceilf(box[2] * s + shift);
        int y0 = (int)floorf(-box[3] * s), y1 = (int)ceilf(-box[1] * s);
        it = atlas_add(key, x1 - x0, y1 - y0, &out);
        it->ox = x0;
        it->oy = y0;
        raster_fill(&p, s, -s, shift - (float)x0, (float)-y0, (Mask){ out, it->w, it->h, atlas_width() });
    } else it = atlas_add(key, 0, 0, &out);
    path_free(&p);
    return it;
}

void text_begin(TextRun *r, FontKind kind, float px, float x, const char *s, size_t bytes)
{
    *r = (TextRun){ s, s + bytes, kind, px, x, 0, -1 };
}

static bool step(TextRun *r, Found *l)
{
    if (r->s >= r->end || !*r->s) return false;
    *l = lookup(r->kind, utf8_next(&r->s));
    if (l->font == r->prev_font && r->prev) {
        Font *f = face(r->kind, l->font);
        if (f) r->x += (float)font_kern(f, r->prev, l->glyph) * font_scale(f, r->px);
    }
    r->prev = l->glyph;
    r->prev_font = l->font;
    return true;
}

bool text_next(TextRun *r, const AtlasItem **item, float *x)
{
    Found l;
    if (!step(r, &l)) return false;
    float whole = floorf(r->x);
    int sub = (int)((r->x - whole) * 4 + .5f);
    if (sub == 4) { sub = 0; whole += 1; }
    const AtlasItem *e = drawn(r->kind, l, r->px, sub);
    *item = e && e->w ? e : NULL;
    *x = whole;
    r->x += l.advance * r->px;
    return true;
}

float text_width_n(FontKind kind, float px, const char *s, size_t bytes)
{
    TextRun r;
    Found l;
    text_begin(&r, kind, px, 0, s, bytes);
    while (step(&r, &l)) r.x += l.advance * px;
    return r.x;
}

float text_width(FontKind kind, float px, const char *s) { return text_width_n(kind, px, s, strlen(s)); }

const AtlasItem *text_sample(const Font *f, u64 id, float px, const char *s)
{
    u64 key = 1ULL << 62 | ((id * 0x9E3779B97F4A7C15ULL ^ (u64)(u32)(px * 8) ^ str_hash(s)) & ((1ULL << 62) - 1));
    const AtlasItem *e = atlas_find(key);
    if (e) return e;
    float k = font_scale(f, px), x = 0, box[4], all[4] = { 1e9f, 1e9f, -1e9f, -1e9f };
    int up = 0, n = 0;
    float at[32];
    int glyph[32];
    Path p = { 0 };
    for (u32 cp; *s && n < COUNT(at); n++) {
        cp = utf8_next(&s);
        glyph[n] = font_glyph(f, cp);
        at[n] = x;
        path_reset(&p, .1f / k);
        if (font_outline(f, glyph[n], &p, box)) {
            all[0] = fmin2(all[0], x + box[0] * k); all[1] = fmin2(all[1], -box[3] * k);
            all[2] = fmax2(all[2], x + box[2] * k); all[3] = fmax2(all[3], -box[1] * k);
        }
        x += (float)font_advance(f, glyph[n]) * k;
    }
    if (all[2] <= all[0]) all[0] = all[1] = all[2] = all[3] = 0;
    int left = (int)floorf(all[0]), w = iclamp((int)ceilf(all[2]) - left, 0, 400), h;
    up = imax((int)floorf(all[1]), (int)(-2 * px));
    h = iclamp((int)ceilf(all[3]) - up, 0, (int)(3 * px));
    u8 *out;
    AtlasItem *it = atlas_add(key, w, h, &out);
    it->ox = left;
    it->oy = up;
    for (int i = 0; i < n && w && h; i++) {
        path_reset(&p, .1f / k);
        if (font_outline(f, glyph[i], &p, box)) raster_fill(&p, k, -k, at[i] - (float)left, (float)-up, (Mask){ out, w, h, atlas_width() });
    }
    path_free(&p);
    return it;
}
