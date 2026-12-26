/* What to export, how, and where. */
#include "app/app.h"
#include "app/files.h"
#include "core/str.h"
#include "doc/paint.h"
#include "files/export.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "panels/picks.h"
#include "platform/clock.h"
#include "platform/file_dialog.h"
#include "ui/dialog.h"
#include "ui/values.h"
#include "window/window.h"

#define LABEL 84.f

static ExportOptions now = { FORMAT_PNG, OUT_SRGB, 90, true, true };
static bool all;
static bool picked, trim = true, each;  /* only what is chosen; as small as it is; and each one in a file */
static char to[1024];
static char proposed[200];              /* the name that was put there and nobody wrote */
static u32 of;                          /* the project those options were chosen for */

typedef struct { ExportOptions o; ExportNote note; u32 *id; int ids; bool trim, each, all; int count; double began; const char *why; char to[1024]; } Work;

static void clean(char *name) { for (char *s = name; *s; s++) if (strchr("<>:\"/\\|?*", *s) || (u8)*s < 32) *s = '_'; }

static void put_extension(void)
{
    char *dot = strrchr(to, '.'), *cut = strrchr(to, '\\');
    if (dot && (!cut || dot > cut)) *dot = 0;
    size_t n = strlen(to);
    snprintf(to + n, sizeof to - n, ".%s", format_ids[now.format]);
}

/* Another name, unless somebody wrote one: what is only a part does not go over the file of all of it. */
static void propose(char *stem)
{
    clean(stem);
    if (!strcmp(stem, proposed)) return;
    char *cut = strrchr(to, '\\'), *name = cut ? cut + 1 : to, *dot = strrchr(name, '.');
    size_t n = dot ? (size_t)(dot - name) : strlen(name);
    if (n == strlen(proposed) && !strncmp(name, proposed, n)) {
        snprintf(name, sizeof to - (size_t)(name - to), "%s.x", stem);
        put_extension();
    }
    str_copy(proposed, sizeof proposed, stem);
}

/* ---- the work ---- */

static void done(void *arg)
{
    Work *w = arg;
    char s[500];
    if (w->why) notice_say(tr(w->why), true);
    else {
        snprintf(s, sizeof s, "%s (%d, %.2f s)", tr("export.done"), w->count, clock_now() - w->began);
        if (w->o.format == FORMAT_SVG) {
            size_t n = strlen(s);
            n += (size_t)snprintf(s + n, sizeof s - n, tr("export.note"), w->note.vectors, w->note.pixels);
            if (w->note.names[0]) snprintf(s + n, sizeof s - n, tr("export.note.names"), w->note.names);
        }
        notice_say(s, false);
    }
    mem_free(w->id);
    mem_free(w);
}

/* A name of a canvas may have what a name of a file cannot. */
static void name_for(const Work *w, const char *name, int i, char *out, size_t cap)
{
    const char *dot = strrchr(w->to, '.');
    char own[64];
    str_copy(own, sizeof own, name);
    clean(own);
    snprintf(out, cap, "%.*s - %02d %s%s", (int)(dot - w->to), w->to, i + 1, own, dot);
}

static const char *pick_name(const Canvas *c, u32 id)
{
    int l = canvas_find_layer(c, id), g = canvas_find_group(c, id);
    return l >= 0 ? c->layer.v[l].name : g >= 0 ? c->group.v[g].name : "";
}

/* Only some layers and groups, together or each one by itself. */
static void some(Project *p, Work *w)
{
    char path[1200];
    for (int i = 0; i < (w->each ? w->ids : 1) && !w->why; i++) {
        Project *one = project_copy(p);
        const bool some_ = export_only(one, p->active, w->each ? w->id + i : w->id, w->each ? 1 : w->ids);
        ExportOptions o = w->o;
        if (w->each) name_for(w, pick_name(p->canvas.v[p->active], w->id[i]), i, path, sizeof path); else str_copy(path, sizeof path, w->to);
        /* with several, one that has nothing is not a reason to stop */
        if (some_ && (!w->trim || export_trim(one, p->active, o.box))) { w->why = export_canvas(one, p->active, &o, path); w->count++; }
        project_free(one);
    }
    if (!w->count && !w->why) w->why = "export.error.empty";
}

static void job(Project *p, void *arg)
{
    Work *w = arg;
    char path[1200];
    w->o.note = &w->note;
    if (!p) w->why = "export.error.write";
    if (p && w->ids) some(p, w);
    for (int i = 0; p && !w->ids && i < p->canvas.n && !w->why; i++) {
        if (w->all) name_for(w, p->canvas.v[i]->name, i, path, sizeof path);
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
    static const char *const formats[FORMAT_COUNT] = { "PNG", "JPEG", "TIFF", "BMP", "SVG" };
    (void)user;
    const Project *p = project_current();
    if (!p) { dialog_close(); return; }
    Rect foot = cut_bottom(&c, dp(DIALOG_FOOT));
    u32 *id;
    picks_tidy(p->canvas.v[p->active]);
    int ids = picks_drawn(p->canvas.v[p->active], &id);
    char chosen_[64];
    if (ids > 1) snprintf(chosen_, sizeof chosen_, "%s (%d)", tr("export.picked"), ids); else str_copy(chosen_, sizeof chosen_, ids ? pick_name(p->canvas.v[p->active], *id) : tr("export.picked"));
    const char *what[2] = { tr("export.document"), chosen_ };
    int which = picked && ids;
    if (segments(ui_id("what", 0), labelled(&c, tr("export.what"), LABEL), what, 2, &which, ids ? 0 : 2)) picked = which;
    const bool part = picked && ids;
    char stem[200];
    if (part && !(each && ids > 1)) snprintf(stem, sizeof stem, "%s - %s", p->name, ids > 1 ? tr("export.picked") : chosen_); else str_copy(stem, sizeof stem, p->name);
    propose(stem);
    int f = (int)now.format;
    if (segments(ui_id("format", 0), labelled(&c, tr("export.format"), LABEL), formats, FORMAT_COUNT, &f, 0)) {
        now.format = (Format)f;
        if (!export_can(now.format, now.color)) now.color = export_best(now.format, p->mode, p->print);
        put_extension();
    }
    const char *names[OUT_COUNT];
    OutColor colors[OUT_COUNT];
    char key[32];
    int n = 0, at = 0;
    for (int i = 0; i < OUT_COUNT; i++) {
        if (!export_can(now.format, (OutColor)i)) continue;
        if (now.color == (OutColor)i) at = n;
        colors[n] = (OutColor)i;
        snprintf(key, sizeof key, "out.%s", out_ids[i]);
        names[n++] = tr(key);
    }
    if (dropdown(ui_id("color", 0), labelled(&c, tr("export.color"), LABEL), names, n, NULL, &at)) now.color = colors[at];
    if (now.format == FORMAT_JPEG) {
        double q = now.quality;
        if (value_short(ui_id("quality", 0), rect(c.x0, c.y0, dp(LABEL + 64), dp(ROW_H)), tr("export.quality"), LABEL, &q, 1, 100, " %")) now.quality = (int)q;
        cut_top(&c, dp(ROW_H + ROW_GAP));
    }
    bool see_through = part;
    for (int i = 0; i < p->canvas.n; i++) see_through |= !p->canvas.v[i]->paper && (all || i == p->active);
    if (see_through && export_can_alpha(now.format, now.color)) toggle(ui_id("alpha", 0), cut_top(&c, dp(20)), tr("export.alpha"), &now.alpha);
    if (now.format != FORMAT_BMP && now.format != FORMAT_SVG && now.color != OUT_BITMAP) toggle(ui_id("profile", 0), cut_top(&c, dp(20)), tr("export.profile"), &now.profile);
    if (part) toggle(ui_id("trim", 0), cut_top(&c, dp(20)), tr("export.trim"), &trim);
    if (part && ids > 1) toggle(ui_id("each", 0), cut_top(&c, dp(20)), tr("export.each"), &each);
    if (!part && p->canvas.n > 1) toggle(ui_id("all", 0), cut_top(&c, dp(20)), tr("export.all"), &all);
    cut_top(&c, dp(ROW_GAP));
    Rect r = labelled(&c, tr("export.to"), LABEL), b = cut_right(&r, dp(ROW_H));
    cut_right(&r, dp(4));
    if (text_field(ui_id("to", 0), r, to, sizeof to, ALIGN_LEFT)) put_extension();
    if (icon_button(ui_id("browse", 0), b, "open", tr("export.browse"), false)) browse();
    if (now.color == OUT_CMYK_COATED || now.color == OUT_CMYK_WEB) draw_paragraph(c, TEXT_SMALL, theme.muted, tr("export.cmyk.note"), true);
    if (now.format == FORMAT_SVG) draw_paragraph(c, TEXT_SMALL, theme.muted, tr("export.svg.note"), true);
    Answer a = dialog_foot(foot, tr("export"), to[0] != 0, NULL);
    if (a != DIALOG_YES) { mem_free(id); if (a != DIALOG_STAY) dialog_close(); return; }
    dialog_close();
    Work *w = mem_alloc(sizeof *w);
    memset(w, 0, sizeof *w);
    w->o = now;
    if (part) { w->id = id; w->ids = ids; w->trim = trim; w->each = each && ids > 1; } else mem_free(id);
    w->all = all && p->canvas.n > 1;
    w->began = clock_now();
    str_copy(w->to, sizeof w->to, to);
    notice_say(tr("export.working"), false);
    paint_freeze(job, w);
}

void export_dialog(bool only)
{
    const Project *p = project_current();
    if (!p) return;
    picked = only;
    if (of != p->id) {
        of = p->id;
        if (p->mode == CM_CMYK && !export_can(now.format, export_best(FORMAT_TIFF, p->mode, p->print))) now.format = FORMAT_TIFF;
        now.color = export_best(now.format, p->mode, p->print);
        all = false;
        char name[200];
        str_copy(name, sizeof name, p->name);
        clean(name);
        str_copy(proposed, sizeof proposed, name);
        files_folder(to, sizeof to);
        size_t n = strlen(to);
        snprintf(to + n, sizeof to - n, "\\%s.x", name);
        put_extension();
    }
    dialog_open("export", 460, 400, view, NULL);
}
