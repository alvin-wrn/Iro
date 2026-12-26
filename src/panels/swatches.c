#include "panels/swatches.h"
#include "canvas/guides.h"
#include "color/modes.h"
#include "core/str.h"
#include "doc/document.h"
#include "i18n/lang.h"
#include "platform/clipboard.h"
#include "script/session.h"
#include "tools/color.h"
#include "ui/menu.h"
#include "ui/widgets.h"

#define CELL 22.f

Swatches swatches;

static char wrong[256];

/* ---- what they are made from ---- */

static struct { u32 rgb, taken; float hue; bool any; } base;

static void take(u32 rgb)
{
    swatches_base(NULL);
    color_set_rgb(rgb);
    base.taken = color_rgb();
}

u32 swatches_base(float *hue)
{
    u32 now = color_rgb();
    if (!base.any || (now != base.taken && now != base.rgb)) {
        base.rgb = now;
        base.any = true;
        base.taken = now;
    }
    if (now == base.rgb) { base.hue = color_hsv().h; base.taken = now; }
    if (hue) *hue = base.hue;
    return base.rgb;
}

/* ---- the variables that are colours ---- */

typedef struct { u32 id, rgb; char name[64]; int part, number; } Saved;       /* part: which palette */
static VEC(Saved) saved;
static VEC(Saved) asked;                /* those that have to be worked out, in the order they will come */
static const Project *seen;             /* only compared */
static u32 seen_project;
static Rules *seen_rules;              /* held, so that no other one can be in its place */
static bool asking, stale;

int palette_part(const char *name, char *palette, size_t cap)
{
    size_t n = strlen(name), k = n;
    while (k && name[k - 1] >= '0' && name[k - 1] <= '9') k--;
    if (k < 2 || k == n || name[k - 1] != '_' || n - k > 6) { str_copy(palette, cap, name); return 0; }
    snprintf(palette, cap, "%.*s", (int)(k - 1), name);
    return atoi(name + k);
}

static bool literal(const char *f, u32 *rgb)
{
    size_t n = strlen(f);
    if (*f != '#' || (n != 4 && n != 7) || strspn(f + 1, "0123456789abcdefABCDEF") != n - 1) return false;
    return parse_hex_color(f, rgb);
}

static void put(u32 id, const char *name, u32 rgb)
{
    int i = 0;
    while (i < saved.n && saved.v[i].id != id) i++;
    if (i == saved.n) { Saved s = { .id = id }; vec_push(&saved, s); }
    str_copy(saved.v[i].name, sizeof saved.v[i].name, name);
    saved.v[i].rgb = 0xFF000000u | rgb;
}

static void came(bool ok, const char *out, const ScriptError *e, void *user)
{
    (void)e; (void)user;
    asking = false;
    for (int i = 0; ok && i < asked.n && out && *out; i++) {
        char line[16];
        size_t n = strcspn(out, "\n");
        u32 rgb;
        snprintf(line, sizeof line, "%.*s", (int)(n < 15 ? n : 15), out);
        if (n < 15 && literal(line, &rgb)) put(asked.v[i].id, asked.v[i].name, rgb);
        out += n + (out[n] != 0);
    }
    ui_dirty_all();
}

/* Those that are written as they are are read here; the others say what they are worth after each change. */
static void look(const Project *p)
{
    if (p == seen && !stale) return;
    if (p->id != seen_project) { saved.n = 0; rules_free(seen_rules); seen_rules = NULL; seen_project = p->id; }
    bool all = p->rules != seen_rules;
    if (asking) { stale = true; return; }
    seen = p;
    stale = false;
    asked.n = 0;
    for (int i = saved.n - 1; i >= 0; i--) if (rules_param(p->rules, saved.v[i].id) < 0) vec_remove(&saved, i);
    for (int i = 0; p->rules && i < p->rules->param.n; i++) {
        const Param *v = &p->rules->param.v[i];
        u32 rgb;
        int at = 0;
        while (at < saved.n && saved.v[at].id != v->id) at++;
        if (literal(v->formula, &rgb)) { put(v->id, v->name, rgb); continue; }
        if (!all && at == saved.n) continue;            /* it was not a colour, and it says the same */
        Saved s = { .id = v->id };
        str_copy(s.name, sizeof s.name, v->name);
        vec_push(&asked, s);
        if (all && at < saved.n) vec_remove(&saved, at);
    }
    if (all) { rules_free(seen_rules); seen_rules = rules_ref(p->rules); }
    if (!asked.n) return;
    StrBuf s = { 0 };
    for (int i = 0; i < asked.n; i++) sb_printf(&s, "print(%s)\n", asked.v[i].name);
    asking = true;
    session_run(s.s, came, NULL);
    sb_free(&s);
}

static int in_order(const void *a, const void *b)
{
    const Saved *x = a, *y = b;
    char p[64], q[64];
    int i = palette_part(x->name, p, sizeof p), k = palette_part(y->name, q, sizeof q), c = strcmp(p, q);
    return c ? c : (i > k) - (i < k);
}

/* ---- what is done with them ---- */

static void done(bool ok, const char *out, const ScriptError *e, void *user)
{
    (void)out; (void)user;
    wrong[0] = 0;
    if (!ok) session_why(e, wrong, sizeof wrong);
    ui_dirty_all();
}

static int last_of(const Rules *r, const char *palette)
{
    char part[64];
    int most = 0;
    for (int i = 0; r && i < r->param.n; i++) { int n = palette_part(r->param.v[i].name, part, sizeof part); if (!strcmp(part, palette)) most = imax(most, n); }
    return most;
}

static void save(const Project *p, const char *palette, const u32 *rgb, int n)
{
    StrBuf s = { 0 };
    int k = last_of(p->rules, palette);
    for (int i = 0; i < n; i++) sb_printf(&s, "doc.param(\"%s_%d\", #%06x)\n", palette, k + i + 1, (unsigned)(rgb[i] & 0xFFFFFF));
    session_run(s.s, done, NULL);
    sb_free(&s);
}

void swatches_keep(const Project *p, const char *palette, const u32 *rgb, int n) { save(p, palette, rgb, n); }

static struct { u32 rgb; char name[64]; } on;      /* the one the menu is about */

static void menu_take(void *u) { (void)u; take(on.rgb); }
static void menu_change(void *u) { (void)u; StrBuf s = { 0 }; sb_printf(&s, "%s = #%06x", on.name, (unsigned)(color_rgb() & 0xFFFFFF)); session_run(s.s, done, NULL); sb_free(&s); }
static void menu_forget(void *u) { (void)u; StrBuf s = { 0 }; sb_printf(&s, "doc.forget(\"%s\")", on.name); session_run(s.s, done, NULL); sb_free(&s); }
static void menu_copy(void *u) { (void)u; clipboard_set(on.name); }

static void link_to(u32 id, const char *prop)
{
    StrBuf s = { 0 };
    sb_printf(&s, "@%u.%s = %s", (unsigned)id, prop, on.name);
    session_run(s.s, done, NULL);
    sb_free(&s);
}

static bool is_text(const Layer *l) { return l->origin && l->origin->kind != ORIGIN_IMAGE; }
static void menu_text(void *u) { (void)u; const Canvas *c = project_canvas(); if (c && is_text(canvas_layer(c))) link_to(canvas_layer(c)->id, "color"); }
static void menu_guide(void *u) { (void)u; const Canvas *c = project_canvas(); int g = c ? guides_chosen(c) : -1; if (g >= 0) link_to(c->guide.v[g].id, "color"); }
static void menu_paper(void *u) { (void)u; const Canvas *c = project_canvas(); if (c) link_to(c->id, "paper"); }

static void menu(const Canvas *c, const Saved *s)
{
    MenuItem m[7] = { 0 };
    static const struct { const char *key; void (*run)(void *); int group; } it[7] = {
        { "swatch.take", menu_take, 0 }, { "swatch.change", menu_change, 0 }, { "swatch.text", menu_text, 1 }, { "swatch.guide", menu_guide, 1 },
        { "swatch.paper", menu_paper, 1 }, { "swatch.copy", menu_copy, 2 }, { "swatch.forget", menu_forget, 2 },
    };
    on.rgb = s->rgb;
    str_copy(on.name, sizeof on.name, s->name);
    for (int i = 0; i < COUNT(it); i++) {
        str_copy(m[i].label, sizeof m[i].label, tr(it[i].key));
        m[i].run = it[i].run;
        m[i].group = it[i].group;
    }
    m[2].disabled = !is_text(canvas_layer(c));
    m[3].disabled = guides_chosen(c) < 0;
    menu_open(m, COUNT(it), (Rect){ in.x, in.y, in.x, in.y });
}

/* ---- */

static Act swatch(u32 id, Rect r, u32 rgb, const char *tip)
{
    Act a = ui_act(id, r);
    draw_rect(rect_inset(r, a.hot ? 0 : 1), dp(3), rgb);
    if (rgb == color_rgb()) {
        float x = (r.x0 + r.x1) / 2, y = (r.y0 + r.y1) / 2, k = dp(2.5f);
        draw_rect((Rect){ x - k, y - k, x + k, y + k }, k, color_grey(rgb) > 140 ? 0xFF000000 : 0xFFFFFFFF);
    }
    if (a.hot) { ui_set_cursor(CURSOR_HAND); ui_tip(id, r, tip); }
    return a;
}

static void tablet(Rect *c, float hue, u32 rgb)
{
    float turn[HARMONY_MOST];
    char tip[16];
    int n = harmony_turns((Harmony)swatches.harmony, turn);
    for (int t = 0; t < HARMONY_TONES; t++) {
        Rect row = cut_top(c, dp(CELL));
        float w = rect_w(row) / (float)n;
        for (int i = 0; i < n; i++) {
            u32 k = harmony_color((Harmony)swatches.harmony, rgb, hue, i, t);
            snprintf(tip, sizeof tip, "#%06X", (unsigned)(k & 0xFFFFFF));
            Rect r = { floorf(row.x0 + w * (float)i), row.y0, floorf(row.x0 + w * (float)(i + 1)), row.y1 };
            if (swatch(ui_id("tone", t * HARMONY_MOST + i), r, k, tip).pressed) take(k);
        }
    }
}

static bool naming;

static void palettes(Rect *c, const Project *p, const Canvas *canvas)
{
    look(p);
    if (saved.n > 1) qsort(saved.v, (size_t)saved.n, sizeof *saved.v, in_order);
    char part[64], next[64], tip[96];
    for (int i = 0; i < saved.n;) {
        palette_part(saved.v[i].name, part, sizeof part);
        int end = i + 1;
        while (end < saved.n && (palette_part(saved.v[end].name, next, sizeof next), !strcmp(part, next))) end++;
        Rect head = cut_top(c, dp(ROW_H));
        if (small_button(ui_id("more", (int)saved.v[i].id), cut_right(&head, dp(ROW_H)), "plus", tr("swatch.add"), true)) { u32 now = color_rgb(); save(p, part, &now, 1); }
        draw_text(head, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, part);
        int per = imax(1, (int)(rect_w(*c) / dp(CELL + 4)));
        for (int k = i; k < end;) {
            Rect row = cut_top(c, dp(CELL));
            for (int x = 0; x < per && k < end; x++, k++) {
                const Saved *s = &saved.v[k];
                snprintf(tip, sizeof tip, "%s  #%06X", s->name, (unsigned)(s->rgb & 0xFFFFFF));
                Rect cell = rect(floorf(row.x0 + rect_w(row) * (float)x / (float)per), row.y0, floorf(rect_w(row) / (float)per), dp(CELL));
                Act a = swatch(ui_id("saved", (int)s->id), cell, s->rgb, tip);
                if (a.pressed) take(s->rgb);
                if (a.menu) menu(canvas, s);
            }
        }
        cut_top(c, dp(ROW_GAP));
        i = end;
    }
}

static bool good_name(const char *s)
{
    if (!*s || (*s >= '0' && *s <= '9')) return false;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_' || (u8)*s >= 0x80)) return false;
    return true;
}

void swatches_draw(Rect *c)
{
    const Project *p = project_current();
    const Canvas *canvas = project_canvas();
    const char *names[HARMONIES];
    char key[40];
    float hue;
    u32 rgb = swatches_base(&hue);
    swatches.harmony = iclamp(swatches.harmony, 0, HARMONIES - 1);
    for (int i = 0; i < HARMONIES; i++) { snprintf(key, sizeof key, "harmony.%s", harmony_ids[i]); names[i] = tr(key); }
    Rect row = cut_top(c, dp(ROW_H));
    if (canvas && small_button(ui_id("save", 0), cut_right(&row, dp(ROW_H)), "save", tr("swatch.save"), true)) { naming = true; text_field_begin(ui_id("name", 0), tr("swatch.name")); }
    dropdown(ui_id("harmony", 0), row, names, HARMONIES, NULL, &swatches.harmony);
    cut_top(c, dp(ROW_GAP));
    if (naming && canvas) {
        char name[64] = "";
        u32 id = ui_id("name", 0);
        bool given = text_field(id, cut_top(c, dp(ROW_H)), name, 48, ALIGN_LEFT);
        cut_top(c, dp(ROW_GAP));
        if (given && *name) {
            u32 own[HARMONY_MOST];
            float turn[HARMONY_MOST];
            int n = harmony_turns((Harmony)swatches.harmony, turn);
            for (char *s = name; *s; s++) if (*s == ' ' || *s == '-') *s = '_';
            for (int i = 0; i < n; i++) own[i] = harmony_color((Harmony)swatches.harmony, rgb, hue, i, HARMONY_TONES / 2);
            if (good_name(name)) save(p, name, own, n); else str_copy(wrong, sizeof wrong, tr("swatch.bad.name"));
        }
        if (!text_field_open(id)) naming = false;
    }
    tablet(c, hue, rgb);
    cut_top(c, dp(ROW_GAP));
    if (canvas) palettes(c, p, canvas);
    if (wrong[0]) cut_top(c, draw_paragraph(*c, TEXT_SMALL, theme.danger, wrong, true));
    cut_top(c, dp(ROW_GAP));
}
