#include "app/bring.h"
#include "app/app.h"
#include "app/files.h"
#include "canvas/view.h"
#include "core/str.h"
#include "doc/edit.h"
#include "files/picture.h"
#include "i18n/lang.h"
#include "jobs/jobs.h"
#include "media/media.h"
#include "platform/clipboard.h"
#include "platform/file_dialog.h"
#include "tools/tool.h"
#include "ui/dialog.h"
#include "window/window.h"

/* One picture on its way to a canvas. */
typedef struct {
    char path[520];             /* or "", and then: */
    u8 *data;
    size_t n;
    ClipKind kind;
    char name[64];
    u32 canvas;
    int w, h, tw, th;           /* of the canvas */
    double aspect, cx, cy;      /* where its middle goes */
    const char *why;
    Edit e;
} Place;

static void placed(void *arg)
{
    Place *p = arg;
    if (p->why) notice_say(tr(p->why), true);
    else {
        notice_say("", false);
        edit_do(p->e);
        tool_choose("move");
    }
    mem_free(p->data);
    mem_free(p);
}

/* As it is, or as big as it fits when it is bigger than the canvas. */
static void lay(const Place *p, int w, int h, double m[6])
{
    double k = fmin(1, fmin(p->w * p->aspect / w, (double)p->h / h)), x = k / p->aspect;
    m[0] = x;
    m[1] = m[3] = 0;
    m[4] = k;
    m[2] = p->cx - w * x / 2;
    m[5] = p->cy - h * k / 2;
    /* on whole pixels when it is not changed, so that it stays exactly as it was */
    if (x == 1 && k == 1) { m[2] = floor(m[2] + .5); m[5] = floor(m[5] + .5); }
}

static void place_job(void *arg)
{
    Place *p = arg;
    Origin o = { .kind = ORIGIN_IMAGE };
    p->e = (Edit){ .kind = EDIT_LAYER_ORIGIN, .canvas = p->canvas, .layer = doc_new_id() };
    if (p->path[0]) {
        double dpi;
        if (placed_load(p->path, &o.w, &o.h, &dpi, &p->why)) {
            p->why = NULL;
            lay(p, o.w, o.h, o.m);
            p->e.origin = origin_new(&o, NULL);
            p->e.store = placed_draw(p->path, p->e.origin, p->tw, p->th);
            str_copy(p->e.path, sizeof p->e.path, p->path);
            placed_forget();
        }
    } else {
        Picture q;
        const char *why = "picture.error.broken";
        if (p->kind == CLIP_PNG ? picture_read(p->data, p->n, &q, &why) : picture_read_dib(p->data, p->n, &q)) {
            Store *all = placed_from(q.px, q.w, q.h);
            double m[6];
            picture_free(&q);
            /* there is no file to make it again from: it is not made smaller */
            Place whole = *p;
            whole.w = imax(p->w, q.w * 100);
            whole.h = imax(p->h, q.h * 100);
            whole.aspect = 1;
            lay(&whole, q.w, q.h, m);
            p->e.kind = EDIT_LAYER_RASTER;
            p->e.store = store_shift(all, (int)m[2], (int)m[5], p->tw, p->th);
            str_copy(p->e.text, sizeof p->e.text, p->name);
            store_free(all);
        } else p->why = why;
    }
    jobs_to_ui(placed, p);
}

static Place *place_new(double cx, double cy)
{
    const Canvas *c = project_canvas();
    Place *p = mem_alloc(sizeof *p);
    p->canvas = c->id;
    p->w = c->w;
    p->h = c->h;
    p->tw = c->tw;
    p->th = c->th;
    p->aspect = project_current()->aspect;
    p->cx = cx;
    p->cy = cy;
    return p;
}

static void place_file(const char *path, double cx, double cy)
{
    Place *p = place_new(cx, cy);
    str_copy(p->path, sizeof p->path, path);
    notice_say(tr("picture.reading"), false);
    jobs_run_blocking(place_job, p);
}

static void chosen(const char *path, void *u)
{
    (void)u;
    const Canvas *c = project_canvas();
    if (path && c) place_file(path, c->w / 2.0, c->h / 2.0);
}

void bring_place(void)
{
    if (project_canvas()) file_ask(&(FileAsk){ .owner = window_handle(), .title = tr("file.place"), .kind = { { tr("picture.kind"), PICTURE_PATTERNS } }, .kinds = 1, .done = chosen });
}

/* ---- dropped and pasted ---- */

void bring_files(const char *paths, float x, float y)
{
    const Canvas *c = project_canvas();
    bool here = c && rect_has(view_now.box, x, y), any = false, unknown = false;
    double cx = here ? view_back_x(x) : c ? c->w / 2.0 : 0, cy = here ? view_back_y(y) : c ? c->h / 2.0 : 0;
    if (dialog_is_open()) return;
    for (const char *s = paths; *s; s += strlen(s) + 1) {
        const char *dot = strrchr(s, '.');
        bool project = dot && (!_stricmp(dot, ".iro") || !_stricmp(dot, ".irop"));
        if (project || (!c && picture_is_file(s))) { files_open(s); return; }       /* one at a time */
        if (!c) { unknown = true; continue; }
        if (picture_is_file(s)) { place_file(s, cx, cy); cx += 24; cy += 24; any = true; }
        else if (resource_kind(s) == RES_FONT) {
            Edit e = { .kind = EDIT_RESOURCE_ADD };
            str_copy(e.path, sizeof e.path, s);
            edit_do(e);
            any = true;
        } else unknown = true;
    }
    if (unknown && !any) notice_say(tr("picture.error.kind"), true);
}

bool bring_can_paste(void) { return clipboard_has_picture(); }

void bring_paste(void)
{
    u8 *data;
    size_t n;
    ClipKind k = clipboard_picture(&data, &n);
    const Canvas *c = project_canvas();
    if (k == CLIP_FILES) bring_files((const char *)data, -1, -1);
    if (!c || (k != CLIP_PNG && k != CLIP_DIB)) { mem_free(data); return; }
    /* in the middle of what is seen, when that is over the canvas */
    double x = view_back_x((view_now.box.x0 + view_now.box.x1) / 2), y = view_back_y((view_now.box.y0 + view_now.box.y1) / 2);
    Place *p = place_new(x > 0 && x < c->w ? x : c->w / 2.0, y > 0 && y < c->h ? y : c->h / 2.0);
    p->data = data;
    p->n = n;
    p->kind = k;
    str_copy(p->name, sizeof p->name, tr("picture.pasted"));
    jobs_run_blocking(place_job, p);
}
