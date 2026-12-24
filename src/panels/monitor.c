/* The resource monitor. In every figure the accent is Iro and the grey is the
   whole device, Iro included. */
#include "app/app.h"
#include "core/str.h"
#include "doc/paint.h"
#include "i18n/lang.h"
#include "panels/panel.h"
#include "platform/power.h"
#include "platform/sampler.h"
#include "render/device.h"
#include "ui/widgets.h"

#define PAST 60
#define CARD_H 160.f

static struct { float all, iro; } past[PAST];
static int npast;
static u32 seen;
static Scroll scroll;

void monitor_sampled(void)
{
    const Sample *s = sampler_last();
    if (s->number == seen) return;
    seen = s->number;
    if (npast == PAST) memmove(past, past + 1, sizeof *past * (size_t)--npast);
    past[npast].all = s->cpu;
    past[npast++].iro = s->cpu_iro;
}

static u32 grey(void) { return color_mix(theme.muted, theme.raised, .35f); }

static const char *percent(float v)
{
    static char b[4][16];
    static int i;
    char *s = b[i = (i + 1) & 3];
    snprintf(s, 16, v > 0 && v < .01f ? "%.1f %%" : "%.0f %%", v * 100);
    return s;
}

static const char *bytes(u64 n)
{
    static char b[4][24];
    static int i;
    char *s = b[i = (i + 1) & 3];
    double v = (double)n;
    if (v >= 1e9) snprintf(s, 24, "%.1f GB", v / (1 << 30));
    else if (v >= 1e6) snprintf(s, 24, "%.0f MB", v / (1 << 20));
    else snprintf(s, 24, "%.0f KB", v / 1024);
    return s;
}

static Rect card(Rect r, const char *icon, const char *title, const char *detail)
{
    draw_rect(r, dp(4), theme.raised);
    r = rect_inset(r, dp(10));
    Rect head = cut_top(&r, dp(18));
    draw_icon(cut_left(&head, dp(22)), icon, 15, theme.accent);
    float w = text_dp(FONT_STRONG, TEXT_BODY, title);
    draw_text(cut_left(&head, w + dp(8)), ALIGN_LEFT, FONT_STRONG, TEXT_BODY, theme.text, title);
    draw_text(head, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, theme.muted, detail);
    cut_top(&r, dp(10));
    return r;
}

/* A ring with the figure of the device inside and that of Iro below. */
static void gauge(Rect r, const char *id, float all, float iro, const char *under)
{
    float d = fmin2(rect_h(r) - dp(22), rect_w(r)), cx = floorf((r.x0 + r.x1) / 2), cy = r.y0 + d / 2;
    float thick = dp(9), turn = 2 * IRO_PI;
    draw_arc(cx, cy, d / 2, thick, 0, 7, theme.press);
    draw_arc(cx, cy, d / 2, thick, 0, fclamp(all, .004f, 1) * turn, grey());
    if (iro > 0) draw_arc(cx, cy, d / 2, thick, 0, fclamp(iro, .004f, 1) * turn, theme.accent);
    draw_text((Rect){ cx - d / 2, cy - dp(14), cx + d / 2, cy + dp(14) }, ALIGN_CENTER, FONT_STRONG, 19, theme.text, percent(all));
    draw_text((Rect){ r.x0 - dp(6), r.y1 - dp(18), r.x1 + dp(6), r.y1 }, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.muted, under);
    if (ui_over(r)) {
        char tip[96];
        snprintf(tip, sizeof tip, "%s %s  \xC2\xB7  Iro %s", tr("monitor.device"), percent(all), percent(iro));
        ui_tip(ui_id(id, 0), r, tip);
    }
}

static const char *iro_of(const char *v)
{
    static char b[2][48];
    static int i;
    char *s = b[i ^= 1];
    snprintf(s, 48, "Iro %s", v);
    return s;
}

/* Each block is a core; each column in it, one of its hardware threads. */
static void cores(Rect r, const Sample *s)
{
    const Topology *t = topology();
    int cols = t->cores;
    float gap = dp(4);
    while (cols > 1 && (rect_w(r) + gap) / (float)cols - gap < dp(18)) cols = (cols + 1) / 2;
    int rows = (t->cores + cols - 1) / cols;
    float w = fmin2((rect_w(r) + gap) / (float)cols - gap, dp(44)), h = (rect_h(r) + gap) / (float)rows - gap;
    for (int i = 0; i < t->cores; i++) {
        const Core *c = &t->core[i];
        Rect b = rect_round(rect(r.x0 + (float)(i % cols) * (w + gap), r.y0 + (float)(i / cols) * (h + gap), w, h));
        draw_rect(b, dp(5), t->hybrid && !c->efficiency ? theme.hover : theme.press);
        Rect in_ = rect_inset(b, dp(3));
        float cw = (rect_w(in_) + dp(2)) / (float)c->count - dp(2);
        char tip[128];
        int n = snprintf(tip, sizeof tip, "%s %d", tr("monitor.core"), i + 1);
        for (int k = 0; k < c->count; k++) {
            float use = s->logical[c->logical[k]], x = in_.x0 + (float)k * (cw + dp(2));
            float top = in_.y1 - fmax2(dp(2), rect_h(in_) * use);
            draw_rect((Rect){ floorf(x), floorf(top), floorf(x + cw), in_.y1 }, dp(2), color_mix(grey(), theme.text, use * .6f));
            if (n < (int)sizeof tip - 24) n += snprintf(tip + n, sizeof tip - (size_t)n, "  \xC2\xB7  %s %d: %s", tr("monitor.thread"), k + 1, percent(use));
        }
        if (ui_over(b)) ui_tip(ui_id("core", i), b, tip);
    }
}

static void history(Rect r)
{
    float step = rect_w(r) / PAST, w = fmax2(1, floorf(step - dp(1)));
    draw_rect((Rect){ r.x0, r.y1 - dp(1), r.x1, r.y1 }, 0, theme.press);
    for (int i = 0; i < npast; i++) {
        float x = floorf(r.x0 + (float)(PAST - npast + i) * step), h = rect_h(r);
        float a = fmax2(1, floorf(h * past[i].all)), m = floorf(h * past[i].iro + .5f);
        draw_rect((Rect){ x, r.y1 - a, x + w, r.y1 }, fmin2(dp(1.5f), w / 2), grey());
        if (m > 0) draw_rect((Rect){ x, r.y1 - m, x + w, r.y1 }, 0, theme.accent);
        if (ui_over((Rect){ x, r.y0, x + step, r.y1 })) {
            char tip[96];
            snprintf(tip, sizeof tip, "%d s  \xC2\xB7  %s %s  \xC2\xB7  Iro %s", i - npast + 1, tr("monitor.device"), percent(past[i].all), percent(past[i].iro));
            ui_tip(ui_id("past", i), (Rect){ x, r.y0, x + w, r.y1 }, tip);
        }
    }
}

static void cpu_card(Rect r, const Sample *s)
{
    char detail[96];
    const Topology *t = topology();
    snprintf(detail, sizeof detail, "%d %s \xC2\xB7 %d %s", t->cores, tr("monitor.cores"), t->logical, tr("monitor.threads"));
    r = card(r, "cpu", tr("monitor.cpu"), detail);
    gauge(cut_left(&r, dp(96)), "cpu", s->cpu, s->cpu_iro, iro_of(percent(s->cpu_iro)));
    cut_left(&r, dp(16));
    Rect past_r = cut_bottom(&r, dp(38));
    cut_bottom(&r, dp(10));
    cores(r, s);
    history(past_r);
}

static void memory_card(Rect r, const Sample *s)
{
    float all = s->ram ? (float)((double)s->ram_used / (double)s->ram) : 0, iro = s->ram ? (float)((double)s->ram_iro / (double)s->ram) : 0;
    char under[96];
    snprintf(under, sizeof under, "Iro %s \xC2\xB7 %s", bytes(s->ram_iro), bytes(s->ram_used));
    gauge(card(r, "memory", tr("monitor.memory"), bytes(s->ram)), "ram", all, iro, under);
}

static void gpu_card(Rect r, const Sample *s, const Adapter *a)
{
    const GpuSample none = { 0 }, *g = &none;
    for (int i = 0; i < s->gpus; i++) if (s->gpu[i].luid_low == a->luid.LowPart && s->gpu[i].luid_high == a->luid.HighPart) g = &s->gpu[i];
    r = card(r, "gpu", tr(a->dedicated ? "monitor.gpu.dedicated" : "monitor.gpu.integrated"), "");
    Rect name = cut_top(&r, dp(16));
    draw_text(name, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, a->name);
    cut_top(&r, dp(4));
    if (!s->gpu_known) { draw_paragraph(r, TEXT_SMALL, theme.muted, tr("monitor.gpu.unknown"), true); return; }
    char under[96];
    snprintf(under, sizeof under, "Iro %s \xC2\xB7 %s", percent(g->iro), bytes(g->iro_memory));
    gauge(r, a->dedicated ? "dgpu" : "igpu", g->total, g->iro, under);
}

/* Those with a job of their own, by name; the workers, which are all alike, as columns. */
static void threads_card(Rect r, const Sample *s)
{
    static const char *const kinds[][2] = {
        { "Interface", "thread.interface" }, { "Paint", "thread.paint" }, { "Monitor", "thread.monitor" }, { "I/O", "thread.io" }
    };
    char detail[48], tip[96];
    snprintf(detail, sizeof detail, "%d", s->threads);
    r = card(r, "threads", tr("monitor.iro.threads"), detail);
    for (int k = 0; k < COUNT(kinds); k++) {
        float use = 0;
        for (int i = 0; i < s->threads; i++) if (str_starts(s->thread[i].name, kinds[k][0])) use = fmax2(use, s->thread[i].use);
        Rect row = cut_top(&r, dp(18));
        draw_text(cut_left(&row, dp(78)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, tr(kinds[k][1]));
        draw_text(cut_right(&row, dp(44)), ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, theme.muted, percent(use));
        float y = floorf((row.y0 + row.y1) / 2);
        draw_rect((Rect){ row.x0, y - dp(3), row.x1, y + dp(3) }, dp(3), theme.press);
        if (use > 0) draw_rect((Rect){ row.x0, y - dp(3), row.x0 + fmax2(dp(6), rect_w(row) * use), y + dp(3) }, dp(3), theme.accent);
    }
    int workers = 0, at = 0;
    for (int i = 0; i < s->threads; i++) workers += str_starts(s->thread[i].name, "Worker");
    if (!workers) return;
    cut_top(&r, dp(4));
    draw_text(cut_top(&r, dp(16)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.text, tr("thread.workers"));
    cut_top(&r, dp(4));
    float step = (rect_w(r) + dp(2)) / (float)workers;
    for (int n = 1; n <= workers; n++) {        /* by number: the list goes by name */
        char name[32];
        float use = 0;
        snprintf(name, sizeof name, "Worker %d", n);
        for (int i = 0; i < s->threads; i++) if (!strcmp(s->thread[i].name, name)) use = s->thread[i].use;
        Rect b = { floorf(r.x0 + step * (float)at), r.y0, 0, r.y1 };
        b.x1 = floorf(r.x0 + step * (float)++at - dp(2));
        draw_rect(b, dp(2), theme.press);
        if (use > 0) draw_rect((Rect){ b.x0, b.y1 - fmax2(dp(2), rect_h(b) * use), b.x1, b.y1 }, dp(2), theme.accent);
        snprintf(tip, sizeof tip, "%s %d: %s", tr("thread.worker"), n, percent(use));
        if (ui_over(b)) ui_tip(ui_id("worker", n), b, tip);
    }
}

static void iro_card(Rect r, const Sample *s)
{
    static const char *const modes[] = { "render.auto", "render.dedicated", "render.integrated", "render.cpu" };
    static const char *const why[] = { "why.chosen", "why.plugged", "why.battery", "why.saver", "why.remote", "why.only", "why.nogpu", "why.failed", "why.starting", "why.screen" };
    Power p = power_now();
    UiStats u = ui_stats();
    char v[5][64];
    r = card(r, "brush", tr("monitor.drawing"), "");
    str_copy(v[0], 64, tr(modes[device_active()]));
    str_copy(v[1], 64, tr(why[device_why()]));
    if (!p.battery) str_copy(v[2], 64, tr("power.mains"));
    else snprintf(v[2], 64, "%s \xC2\xB7 %d %%", tr(p.plugged ? "power.plugged" : "power.battery"), imax(0, p.percent));
    snprintf(v[3], 64, "%.1f + %.1f ms", u.build_ms, u.draw_ms);
    snprintf(v[4], 64, "%s / s", bytes((u64)s->disk_iro));
    static const char *const names[] = { "monitor.renderer", "monitor.reason", "monitor.power", "monitor.frame", "monitor.disk" };
    for (int i = 0; i < 5; i++) {
        Rect row = cut_top(&r, dp(24));
        draw_text(row, ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, tr(names[i]));
        row.x0 += text_dp(FONT_REGULAR, TEXT_SMALL, tr(names[i])) + dp(10);
        draw_text(row, ALIGN_RIGHT, FONT_STRONG, TEXT_SMALL, theme.text, v[i]);
    }
}

static void legend(Rect r)
{
    const struct { u32 c; const char *s; } k[2] = { { theme.accent, "Iro" }, { grey(), tr("monitor.device.all") } };
    for (int i = 0; i < 2; i++) {
        Rect dot = cut_left(&r, dp(10));
        float cy = floorf((dot.y0 + dot.y1) / 2);
        draw_rect(rect(dot.x0, cy - dp(5), dp(10), dp(10)), dp(3), k[i].c);
        cut_left(&r, dp(6));
        draw_text(cut_left(&r, text_dp(FONT_REGULAR, TEXT_SMALL, k[i].s) + dp(16)), ALIGN_LEFT, FONT_REGULAR, TEXT_SMALL, theme.muted, k[i].s);
    }
    draw_text(r, ALIGN_RIGHT, FONT_REGULAR, TEXT_SMALL, theme.muted, topology()->name);
}

static void draw(Rect r, void *user)
{
    (void)user;
    const Sample *s = sampler_last();
    const Adapters *a = device_adapters();
    r = rect_inset(r, dp(10));
    Rect view = r, c = scroll_begin(ui_id("scroll", 0), view, &scroll);
    float top = c.y0, gap = dp(4), room = rect_w(c);
    legend(cut_top(&c, dp(22)));
    cut_top(&c, dp(4));
    if (!s->number) {
        draw_text(cut_top(&c, dp(60)), ALIGN_CENTER, FONT_REGULAR, TEXT_BODY, theme.muted, tr("monitor.measuring"));
        scroll_end(ui_id("scroll", 0), view, &scroll, c.y0 - top);
        return;
    }
    /* as many columns as fit; the processor takes two when there are */
    int cards = 4 + a->n, cols = iclamp((int)((room + gap) / dp(190)), 1, cards + 1);
    float w = floorf((room + gap) / (float)cols - gap), h = dp(CARD_H);
    int col = 0;
    float y = c.y0;
    for (int i = 0; i < cards; i++) {
        int span = i == 0 && cols > 1 ? 2 : 1;
        if (col + span > cols) { col = 0; y += h + gap; }
        Rect b = rect(c.x0 + (float)col * (w + gap), y, w * (float)span + gap * (float)(span - 1), h);
        if (i == 0) cpu_card(b, s);
        else if (i == 1) memory_card(b, s);
        else if (i < 2 + a->n) gpu_card(b, s, &a->v[i - 2]);
        else if (i == 2 + a->n) threads_card(b, s);
        else iro_card(b, s);
        col += span;
    }
    scroll_end(ui_id("scroll", 0), view, &scroll, y + h - top);
}

static void visible(bool on) { sampler_watch(on); }

void panel_monitor_register(void)
{
    panel_add(&(Panel){ .id = "monitor", .title = "panel.monitor", .icon = "monitor", .home = HOME_BOTTOM, .size = 230, .draw = draw, .visible = visible });
}
