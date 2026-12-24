/* The files the project uses: fonts, pictures and others. */
#include "core/str.h"
#include "doc/edit.h"
#include "files/resources.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "panels/panel.h"
#include "platform/file_dialog.h"
#include "ui/widgets.h"
#include "window/window.h"

#define ROW 34.f

static Scroll scroll;

/* Whether each one is there is asked on another thread: a disk may be slow. */
typedef struct { u32 project, changes; int n; bool missing[]; } Check;
static Check *known;
static bool asking;

static void checked(void *arg) { mem_free(known); known = arg; asking = false; ui_dirty_all(); }

typedef struct { u32 project, changes; int n; Resource r[]; } Ask;

static void check(void *arg)
{
    Ask *a = arg;
    Check *c = mem_alloc(sizeof *c + (size_t)a->n);
    Project p = { .id = a->project };
    c->project = a->project;
    c->changes = a->changes;
    c->n = a->n;
    for (int i = 0; i < a->n; i++) c->missing[i] = !resource_exists(&p, &a->r[i]);
    mem_free(a);
    jobs_to_ui(checked, c);
}

static bool fresh(const Project *p) { return known && known->project == p->id && known->changes == p->changes && known->n == p->res.n; }

static void ask(const Project *p)
{
    if (asking || fresh(p) || !p->res.n) return;
    Ask *a = mem_alloc(sizeof *a + (size_t)p->res.n * sizeof *a->r);
    a->project = p->id;
    a->changes = p->changes;
    a->n = p->res.n;
    memcpy(a->r, p->res.v, (size_t)p->res.n * sizeof *a->r);
    asking = true;
    jobs_run_blocking(check, a);
}

static void chosen(const char *path, void *u)
{
    (void)u;
    if (!path) return;
    Edit e = { .kind = EDIT_RESOURCE_ADD };
    str_copy(e.path, sizeof e.path, path);
    edit_do(e);
}

static void draw(Rect r, void *user)
{
    (void)user;
    static const char *const icons[RES_KINDS] = { "font", "picture", "open" };
    static const char *const about[MEDIA_COUNT] = { "media.link", "media.folder", "media.pack" };
    const Project *p = project_current();
    if (!p) return;
    r = rect_inset(r, dp(6));
    Rect foot = cut_bottom(&r, dp(24));
    if (small_button(ui_id("add", 0), cut_left(&foot, dp(26)), "plus", tr("resource.add"), true))
        file_ask(&(FileAsk){ .owner = window_handle(), .title = tr("resource.add"), .kind = { { "*", "*.*" } }, .kinds = 1, .done = chosen });
    cut_left(&foot, dp(6));
    draw_text(foot, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(about[p->media]));
    cut_bottom(&r, dp(4));
    if (!p->res.n) { draw_paragraph(rect_inset(r, dp(6)), TEXT_SMALL, theme.muted, tr("resource.none"), true); return; }
    ask(p);
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0;
    for (int i = 0; i < p->res.n; i++) {
        const Resource *x = &p->res.v[i];
        Rect row = cut_top(&c, dp(ROW));
        cut_top(&c, dp(1));
        if (rect_empty(rect_and(row, view))) continue;
        bool gone = fresh(p) && known->missing[i];
        char where[520];
        resource_where(p, x, where, sizeof where);
        for (char *s = where; *s; s++) if (*s == '|') *s = '\\';
        draw_rect(row, dp(3), ui_over(row) ? theme.hover : theme.raised);
        if (small_button(ui_id("remove", i), cut_right(&row, dp(26)), "trash", tr("resource.delete"), true)) edit_do((Edit){ .kind = EDIT_RESOURCE_DELETE, .a = i });
        if (ui_over(row)) ui_tip(ui_id("row", i), row, where);
        draw_icon(cut_left(&row, dp(30)), gone ? "missing" : icons[x->kind], 15, gone ? theme.danger : theme.accent);
        float cy = floorf((row.y0 + row.y1) / 2);
        draw_text((Rect){ row.x0, cy - dp(15), row.x1, cy }, ALIGN_LEFT, FONT_REGULAR, TEXT_BODY, theme.text, x->name);
        draw_text((Rect){ row.x0, cy, row.x1, cy + dp(14) }, ALIGN_LEFT, FONT_REGULAR, 10, gone ? theme.danger : theme.muted, gone ? tr("resource.missing") : where);
    }
    scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
}

void panel_resources_register(void)
{
    panel_add(&(Panel){ .id = "resources", .works = true, .title = "panel.resources", .icon = "folder", .home = HOME_RIGHT, .size = 256, .draw = draw });
}