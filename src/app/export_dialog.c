/* What to export, how, and where. */
#include "app/app.h"
#include "app/files.h"
#include "core/str.h"
#include "doc/paint.h"
#include "files/export.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "platform/file_dialog.h"
#include "ui/dialog.h"
#include "ui/values.h"
#include "window/window.h"

#define LABEL 84.f

static ExportOptions now = { FORMAT_PNG, OUT_SRGB, 90, true, true };
static bool all;
static char to[1024];
static u32 of;                          /* the project those options were chosen for */

typedef struct { ExportOptions o; bool all; int count; double began; const char *why; char to[1024]; } Work;

static void put_extension(void)
{
    char *dot = strrchr(to, '.'), *cut = strrchr(to, '\\');
    if (dot && (!cut || dot > cut)) *dot = 0;
    size_t n = strlen(to);
    snprintf(to + n, sizeof to - n, ".%s", format_ids[now.format]);
}

/* ---- the work ---- */

static void done(void *arg)
{
    Work *w = arg;
    char s[200];
    if (w->why) notice_say(tr(w->why), true);
    else {
        snprintf(s, sizeof s, "%s (%d, %.2f s)", tr("export.done"), w->count, clock_now() - w->began);
        notice_say(s, false);
    }
    mem_free(w);
}

/* A name of a canvas may have what a name of a file cannot. */
static void name_for(const Work *w, const Project *p, int i, char *out, size_t cap)
{
    const char *dot = strrchr(w->to, '.');
    char clean[64];
    str_copy(clean, sizeof clean, p->canvas.v[i]->name);
    for (char *c = clean; *c; c++) if (strchr("<>:\"/\\|?*", *c) || (u8)*c < 32) *c = '_';
    snprintf(out, cap, "%.*s - %02d %s%s", (int)(dot - w->to), w->to, i + 1, clean, dot);
}

static void job(Project *p, void *arg)
{
    Work *w = arg;
    char path[1200];
    if (!p) w->why = "export.error.write";
    for (int i = 0; p && i < p->canvas.n && !w->why; i++) {
        if (w->all) name_for(w, p, i, path, sizeof path);
        else if (i == p->active) str_copy(path, sizeof path, w->to);
        else continue;
        w->why = export_canvas(p, i, &w->o, path);
        w->count++;
    }
    project_free(p);
    jobs_to_ui(done, w);
}

/* ---- the dialog ---- */

static void chosen(const char *path, void *u)
{
    (void)u;
    if (!path) return;
    str_copy(to, sizeof to, path);
    put_extension();
    ui_dirty_all();
}

static void browse(void)
{
    char folder[1024], pattern[16];
    str_copy(folder, sizeof folder, to);
    char *cut = strrchr(folder, '\\');
    if (cut) *cut = 0;
    snprintf(pattern, sizeof pattern, "*.%s", format_ids[now.format]);
    file_ask(&(FileAsk){ .owner = window_handle(), .save = true, .title = tr("export"), .kind = { { format_ids[now.format], pattern } }, .kinds = 1, .folder = folder, .name = cut ? to + (cut - folder) + 1 : to, .ext = format_ids[now.format], .done = chosen });
}

static void view(Rect c, void *user)
{
    static const char *const formats[FORMAT_COUNT] = { "PNG", "JPEG", "TIFF", "BMP" };
    (void)user;
    const Project *p = project_current();
    if (!p) { dialog_close(); return; }
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    int f = (int)now.format;
    if (segments(ui_id("format", 0), labelled(&c, tr("export.format"), LABEL), formats, FORMAT_COUNT, &f, 0)) {
        now.format = (Format)f;
        if (!export_can(now.format, now.color)) now.color = export_best(now.format, p->mode, p->print);
        put_extension();
    }
    const char *names[OUT_COUNT];
    OutColor ids[OUT_COUNT];
    char key[32];
    int n = 0, at = 0;
    for (int i = 0; i < OUT_COUNT; i++) {
        if (!export_can(now.format, (OutColor)i)) continue;
        if (now.color == (OutColor)i) at = n;
        ids[n] = (OutColor)i;
        snprintf(key, sizeof key, "out.%s", out_ids[i]);
        names[n++] = tr(key);
    }
    if (dropdown(ui_id("color", 0), labelled(&c, tr("export.color"), LABEL), names, n, NULL, &at)) now.color = ids[at];
    if (now.format == FORMAT_JPEG) {
        double q = now.quality;
        if (value_short(ui_id("quality", 0), rect(c.x0, c.y0, dp(LABEL + 64), dp(ROW_H)), tr("export.quality"), LABEL, &q, 1, 100, " %")) now.quality = (int)q;
        cut_top(&c, dp(ROW_H + ROW_GAP));
    }
    bool see_through = false;
    for (int i = 0; i < p->canvas.n; i++) see_through |= !p->canvas.v[i]->paper && (all || i == p->active);
    if (see_through && export_can_alpha(now.format, now.color)) toggle(ui_id("alpha", 0), cut_top(&c, dp(20)), tr("export.alpha"), &now.alpha);
    if (now.format != FORMAT_BMP && now.color != OUT_BITMAP) toggle(ui_id("profile", 0), cut_top(&c, dp(20)), tr("export.profile"), &now.profile);
    if (p->canvas.n > 1) toggle(ui_id("all", 0), cut_top(&c, dp(20)), tr("export.all"), &all);
    cut_top(&c, dp(ROW_GAP));
    Rect r = labelled(&c, tr("export.to"), LABEL), b = cut_right(&r, dp(ROW_H));
    cut_right(&r, dp(4));
    if (text_field(ui_id("to", 0), r, to, sizeof to, ALIGN_LEFT)) put_extension();
    if (icon_button(ui_id("browse", 0), b, "open", tr("export.browse"), false)) browse();
    if (now.color == OUT_CMYK_COATED || now.color == OUT_CMYK_WEB) draw_paragraph(c, TEXT_SMALL, theme.muted, tr("export.cmyk.note"), true);
    Answer a = dialog_foot(foot, tr("export"), to[0] != 0, NULL);
    if (a == DIALOG_STAY) return;
    dialog_close();
    if (a != DIALOG_YES) return;
    Work *w = mem_alloc(sizeof *w);
    w->o = now;
    w->all = all && p->canvas.n > 1;
    w->began = clock_now();
    str_copy(w->to, sizeof w->to, to);
    notice_say(tr("export.working"), false);
    paint_freeze(job, w);
}

void export_dialog(void)
{
    const Project *p = project_current();
    if (!p) return;
    if (of != p->id) {
        of = p->id;
        if (p->mode == CM_CMYK && !export_can(now.format, export_best(FORMAT_TIFF, p->mode, p->print))) now.format = FORMAT_TIFF;
        now.color = export_best(now.format, p->mode, p->print);
        all = false;
        char name[100];
        str_copy(name, sizeof name, p->name);
        for (char *s = name; *s; s++) if (strchr("<>:\"/\\|?*", *s) || (u8)*s < 32) *s = '_';
        files_folder(to, sizeof to);
        size_t n = strlen(to);
        snprintf(to + n, sizeof to - n, "\\%s.x", name);
        put_extension();
    }
    dialog_open("export", 460, 330, view, NULL);
}
