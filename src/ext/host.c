/* What an extension can call: a thin layer between sdk/iro.h and the insides of
   Iro, which can then change without breaking anybody. */
#include "app/commands.h"
#include "app/version.h"
#include "core/str.h"
#include "doc/paint.h"
#include "dock/dock.h"
#include "ext/ext.h"
#include "ext/ext_internal.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "panels/panel.h"
#include "platform/win.h"
#include "tools/color.h"
#include "tools/tool.h"
#include "ui/values.h"

/* Callbacks of an extension have other types than ours. Each thing it adds keeps
   its own record, and small functions pass from one to the other. They are never
   freed one by one: there are few, and the DLL they point to goes with them. */
typedef struct { void (*draw)(IroRect, void *); void *user; } PanelLink;
typedef struct { IroCommand c; } CommandLink;
typedef struct { IroTool t; } ToolLink;

static float un(float v) { return v / ui_scale(); }
static Rect in_px(IroRect r) { return rect_round((Rect){ r.x * ui_scale(), r.y * ui_scale(), (r.x + r.w) * ui_scale(), (r.y + r.h) * ui_scale() }); }
static IroRect in_units(Rect r) { return (IroRect){ un(r.x0), un(r.y0), un(rect_w(r)), un(rect_h(r)) }; }

/* "extension/name", so that two extensions can use the same name. */
static bool full_id(char *out, size_t cap, const IroExtension *self, const char *id)
{
    int n = id && *id ? snprintf(out, cap, "%s/%s", self->id, id) : -1;
    return n > 0 && (size_t)n < cap;
}

static bool copy_icon(char *out, size_t cap, const char *icon)
{
    if (icon && strlen(icon) >= cap) return false;
    str_copy(out, cap, icon && *icon ? icon : "puzzle");
    return true;
}

static void panel_draw(Rect r, void *user) { const PanelLink *l = user; l->draw(in_units(r), l->user); }

static int add_panel(IroExtension *self, const IroPanel *p)
{
    Panel n = { .home = (PanelHome)iclamp((int)p->side, 0, 3), .size = p->size, .draw = panel_draw, .owner = self };
    if (!p->draw || !p->title || !full_id(n.id, sizeof n.id, self, p->id) || !copy_icon(n.icon, sizeof n.icon, p->icon)) return 0;
    str_copy(n.title, sizeof n.title, p->title);
    PanelLink *l = mem_alloc(sizeof *l);
    l->draw = p->draw;
    l->user = p->user;
    n.user = l;
    panel_add(&n);
    command_add_panel(panel_find(n.id));
    return 1;
}

static void command_run_link(void *user) { const CommandLink *l = user; l->c.run(l->c.user); }
static bool command_enabled(void *user) { const CommandLink *l = user; return l->c.enabled(l->c.user) != 0; }
static bool command_checked(void *user) { const CommandLink *l = user; return l->c.checked(l->c.user) != 0; }

static int add_command(IroExtension *self, const IroCommand *c)
{
    Command n = { .group = 12, .key = c->key, .ctrl = c->key != 0, .run = command_run_link, .owner = self };
    if (!c->run || !c->label || !full_id(n.id, sizeof n.id, self, c->id) || !copy_icon(n.icon, sizeof n.icon, c->icon)) return 0;
    str_copy(n.label, sizeof n.label, c->label);
    str_copy(n.menu, sizeof n.menu, c->menus);
    CommandLink *l = mem_alloc(sizeof *l);
    l->c = *c;
    n.user = l;
    if (c->enabled) n.enabled = command_enabled;
    if (c->checked) n.checked = command_checked;
    command_add(&n);
    return 1;
}

static IroPointer pointer(const ToolEvent *e) { return (IroPointer){ e->x, e->y, e->shift, e->ctrl, e->alt }; }
static void tool_down(const ToolEvent *e, void *user) { const ToolLink *l = user; l->t.down(pointer(e), l->t.user); }
static void tool_move(const ToolEvent *e, void *user) { const ToolLink *l = user; l->t.move(pointer(e), l->t.user); }
static void tool_up(const ToolEvent *e, void *user) { const ToolLink *l = user; l->t.up(pointer(e), l->t.user); }
static float tool_size(void *user) { const ToolLink *l = user; return l->t.size(l->t.user); }
static float tool_options(Rect r, void *user)
{
    const ToolLink *l = user;
    r.y1 = r.y0 + dp(4000);
    return l->t.options(in_units(r), l->t.user) * ui_scale();
}

static int add_tool(IroExtension *self, const IroTool *t)
{
    Tool n = { .cursor = CURSOR_CROSS, .owner = self };
    if (!t->name || !full_id(n.id, sizeof n.id, self, t->id) || !copy_icon(n.icon, sizeof n.icon, t->icon)) return 0;
    str_copy(n.name, sizeof n.name, t->name);
    ToolLink *l = mem_alloc(sizeof *l);
    l->t = *t;
    n.user = l;
    if (t->down) n.down = tool_down;
    if (t->move) n.move = tool_move;
    if (t->up) n.up = tool_up;
    if (t->size) n.size = tool_size;
    if (t->options) n.options = tool_options;
    tool_add(&n);
    return 1;
}

/* ---- the program ---- */

static uint32_t theme_color(IroThemeColor w)
{
    const u32 c[] = { theme.surface, theme.raised, theme.hover, theme.text, theme.muted, theme.accent, theme.on_accent, theme.danger };
    return (unsigned)w < (unsigned)COUNT(c) ? c[w] : theme.text;
}

static void open_panel(IroExtension *self, const char *id)
{
    char full[64];
    if (full_id(full, sizeof full, self, id)) dock_open(full);
}

static void log_text(IroExtension *self, const char *s)
{
    StrBuf b = { 0 };
    sb_printf(&b, "[%s] %s\n", self->id, s);
    wchar_t *w = utf8_to_wide(b.s);
    OutputDebugStringW(w);
    mem_free(w);
    sb_free(&b);
}

typedef struct { void (*work)(void *); void (*done)(void *); void *user; } ExtJob;
static volatile LONG pending;

static void job_done(void *arg)
{
    ExtJob *j = arg;
    if (j->done) j->done(j->user);
    mem_free(j);
    InterlockedDecrement(&pending);
}

static void job_work(void *arg)
{
    ExtJob *j = arg;
    j->work(j->user);
    jobs_to_ui(job_done, j);
}

static void job(void (*work)(void *), void (*done)(void *), void *user)
{
    ExtJob *j = mem_alloc(sizeof *j);
    j->work = work;
    j->done = done;
    j->user = user;
    InterlockedIncrement(&pending);
    jobs_run(job_work, j);
}

void ext_wait_jobs(void)
{
    while (pending > 0) { jobs_drain_ui(); Sleep(1); }
}

/* ---- the picture ---- */

static int picture_size(int *w, int *h)
{
    const Canvas *d = project_canvas();
    if (!d) return 0;
    if (w) *w = d->w;
    if (h) *h = d->h;
    return 1;
}

static void stroke_begin(const IroBrush *b)
{
    Brush k = { 0xFF000000u | b->color, fclamp(b->size, .5f, 5000), fclamp(b->hardness, 0, 1), fclamp(b->opacity, 0, 1),
                fclamp(b->flow, 0, 1), fclamp(b->spacing, .01f, 10), b->erase != 0 };
    paint_begin(&k);
}

static void stroke_dab(float x, float y, float size, float a) { paint_dab(x, y, fclamp(size, .5f, 5000), fclamp(a, 0, 1)); }

/* ---- drawing and controls ---- */

static void fill(IroRect r, float radius, uint32_t c) { draw_rect(in_px(r), radius * ui_scale(), c); }
static void text(IroRect r, int align, int strong, float size, uint32_t c, const char *s)
{
    draw_text(in_px(r), (Align)iclamp(align, 0, 2), strong ? FONT_STRONG : FONT_REGULAR, size, c, s);
}
static float width_of(int strong, float size, const char *s) { return un(text_dp(strong ? FONT_STRONG : FONT_REGULAR, size, s)); }
static void icon(IroRect r, const char *path, float size, uint32_t c) { draw_icon(in_px(r), path, size, c); }

static int button_(const char *id, IroRect r, const char *label, int primary)
{
    return button(ui_id(id, 0), in_px(r), label, primary ? BUTTON_PRIMARY : BUTTON_PLAIN, true);
}

static int toggle_(const char *id, IroRect r, const char *label, int *on)
{
    bool b = *on != 0, hit = toggle(ui_id(id, 0), in_px(r), label, &b);
    *on = b;
    return hit;
}

static int slider_(const char *id, IroRect r, const char *label, double *v, double lo, double hi, const char *unit)
{
    return value_field(ui_id(id, 0), in_px(r), label, v, lo, hi, false, unit ? unit : "");
}

static int field(const char *id, IroRect r, char *buf, size_t cap) { return text_field(ui_id(id, 0), in_px(r), buf, cap, ALIGN_LEFT); }

static int area(const char *id, IroRect r, const char *tip)
{
    u32 i = ui_id(id, 0);
    Rect b = in_px(r);
    Act a = ui_act(i, b);
    if (a.hot && tip) ui_tip(i, b, tip);
    if (a.clicked) ui_dirty_all();
    return (a.hot ? 1 : 0) | (a.held ? 2 : 0) | (a.clicked ? 4 : 0) | (a.menu ? 8 : 0);
}

static void mouse(float *x, float *y) { *x = un(in.x); *y = un(in.y); }
static void open_menu(const char *menu) { command_menu(menu, (Rect){ in.x, in.y, in.x, in.y }); }

const IroHost ext_host = {
    .api = IRO_API, .size = sizeof(IroHost), .version = IRO_VERSION,
    .add_panel = add_panel, .add_command = add_command, .add_tool = add_tool,
    .language = lang_code, .theme_color = theme_color, .open_panel = open_panel, .redraw = ui_dirty_all,
    .log = log_text, .job = job, .to_ui = jobs_to_ui,
    .picture_size = picture_size, .color = color_rgb, .set_color = color_set_rgb,
    .stroke_begin = stroke_begin, .stroke_to = paint_to, .stroke_dab = stroke_dab, .stroke_end = paint_end, .filter = paint_filter,
    .fill = fill, .text = text, .text_width = width_of, .icon = icon,
    .button = button_, .toggle = toggle_, .slider = slider_, .text_field = field, .area = area, .mouse = mouse,
    .open_menu = open_menu,
};
