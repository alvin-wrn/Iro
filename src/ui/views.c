/* The stack of views: running the dirty ones, finding what changed, drawing it. */
#include "core/str.h"
#include "platform/clock.h"
#include "render/device.h"
#include "ui/ui_internal.h"

typedef struct {
    u32 id;
    Rect r;
    ViewFn fn;
    void *user;
    CmdVec list[2];
    int cur;
    bool dirty, live;
    float margin;
    double wake;
} View;

#define TIP_VIEW 0x7197u
#define TIP_DELAY .55

Input in;
static VEC(View *) stack, order;
static View *running;
static void (*layout_fn)(void);
static float scale = 1;
static int win_w = 1, win_h = 1;
static bool in_frame, again, everything, layout_dirty = true;
static u32 gesture = 1, hover_view, active, active_view, focus;
static Cursor cursor;
static Damage damage;
static UiStats stats;
static struct { u32 id, shown; Rect r; char text[96]; double since; } tip;

static View *find(u32 id)
{
    for (int i = 0; i < stack.n; i++) if (stack.v[i]->id == id) return stack.v[i];
    return NULL;
}

void ui_init(void (*layout)(void), float s) { layout_fn = layout; scale = s; }
void ui_set_scale(float s) { scale = s; ui_dirty_all(); }
float ui_scale(void) { return scale; }
float dp(float v) { return floorf(v * scale + .5f); }
Rect ui_window(void) { return (Rect){ 0, 0, (float)win_w, (float)win_h }; }
UiStats ui_stats(void) { return stats; }

void ui_set_size(int w, int h)
{
    win_w = w;
    win_h = h;
    ui_dirty_all();
    everything = true;
}

void ui_view(u32 id, Rect r, ViewFn fn, void *user)
{
    View *v = find(id);
    if (!v) {
        v = mem_alloc(sizeof *v);
        v->id = id;
        v->dirty = true;
        v->wake = -1;
        vec_push(&stack, v);
    }
    if (memcmp(&v->r, &r, sizeof r) || v->fn != fn || v->user != user) v->dirty = true;
    v->r = r;
    v->fn = fn;
    v->user = user;
    v->live = true;
    v->margin = 0;
    vec_push(&order, v);
}

void ui_view_shadow(float margin) { order.v[order.n - 1]->margin = margin; }

void ui_dirty(u32 id)
{
    View *v = find(id);
    if (v) v->dirty = true;
    again = true;
}

void ui_dirty_all(void)
{
    for (int i = 0; i < stack.n; i++) stack.v[i]->dirty = true;
    layout_dirty = again = true;
}

void ui_redraw_all(void) { ui_dirty_all(); everything = true; }

bool ui_pending(void)
{
    if (everything || layout_dirty || again || damage.n) return true;      /* damage: a click is answered at once but drawn later */
    for (int i = 0; i < stack.n; i++) if (stack.v[i]->dirty) return true;
    return false;
}

/* ---- finding what changed ---- */

static void changed(Rect r) { damage_add(&damage, r, win_w, win_h); }
static Rect bounds(const Cmd *c)
{
    Rect r = rect_and((Rect){ floorf(c->r.x0), floorf(c->r.y0), ceilf(c->r.x1), ceilf(c->r.y1) }, c->clip);
    return rect_empty(r) ? (Rect){ 0, 0, 0, 0 } : r;
}
static bool same(const Cmd *a, const Cmd *b) { return !memcmp(a, b, sizeof *a); }

static void compare(const CmdVec *a, const CmdVec *b)
{
    int head = 0, tail = 0, least = imin(a->n, b->n);
    while (head < least && same(&a->v[head], &b->v[head])) head++;
    while (tail < least - head && same(&a->v[a->n - 1 - tail], &b->v[b->n - 1 - tail])) tail++;
    if (a->n == b->n) {
        for (int i = head; i < a->n - tail; i++) {
            if (same(&a->v[i], &b->v[i])) continue;
            changed(bounds(&a->v[i]));
            changed(bounds(&b->v[i]));
        }
        return;
    }
    Rect all = { 0, 0, 0, 0 };
    for (int i = head; i < a->n - tail; i++) all = rect_or(all, bounds(&a->v[i]));
    for (int i = head; i < b->n - tail; i++) all = rect_or(all, bounds(&b->v[i]));
    changed(all);
}

static u32 runs;
u32 ui_view_now(void) { return running ? running->id : 0; }
u32 ui_run(void) { return runs; }

static void run(View *v)
{
    runs++;
    v->dirty = false;
    v->wake = -1;
    if (v->id == hover_view) { cursor = CURSOR_ARROW; tip.id = 0; }
    v->cur ^= 1;
    CmdVec *out = &v->list[v->cur];
    out->n = 0;
    running = v;
    draw_begin(out, v->r);
    v->fn(v->r, v->user);
    running = NULL;
    compare(&v->list[v->cur ^ 1], out);
}

/* ---- the tooltip is a view like the others ---- */

static void tip_view(Rect r, void *user)
{
    (void)user;
    Rect box = rect_inset(r, dp(8));
    draw_shadow(box, dp(3), dp(8));
    draw_rect(box, dp(3), theme.popup);
    draw_text(box, ALIGN_CENTER, FONT_REGULAR, TEXT_SMALL, theme.text, tip.text);
}

static void tip_layout(void)
{
    if (!tip.shown || !tip.text[0]) return;
    float w = text_dp(FONT_REGULAR, TEXT_SMALL, tip.text) + dp(14), h = dp(22), out = dp(8);
    float x = fclamp((tip.r.x0 + tip.r.x1 - w) / 2, dp(4), (float)win_w - w - dp(4));
    float y = tip.r.y1 + dp(6) + h > (float)win_h ? tip.r.y0 - dp(6) - h : tip.r.y1 + dp(6);
    ui_view(TIP_VIEW, rect_inset(rect(floorf(x), floorf(y), ceilf(w), h), -out), tip_view, NULL);
}

/* ---- a frame ---- */

static void place(void)
{
    layout_dirty = false;
    order.n = 0;
    for (int i = 0; i < stack.n; i++) stack.v[i]->live = false;
    layout_fn();
    tip_layout();
    for (int i = 0; i < stack.n;) {
        View *v = stack.v[i];
        if (v->live) { i++; continue; }
        CmdVec none = { 0 };
        compare(&v->list[v->cur], &none);
        vec_free(&v->list[0]);
        vec_free(&v->list[1]);
        mem_free(v);
        vec_remove(&stack, i);
    }
    hover_view = 0;
    if (in.inside || active)
        for (int i = order.n - 1; i >= 0 && !hover_view; i--)
            if (order.v[i]->id != TIP_VIEW && rect_has(rect_inset(order.v[i]->r, order.v[i]->margin), in.x, in.y)) hover_view = order.v[i]->id;
    if (active_view) hover_view = active_view;
}

static void end_input(void)
{
    if (!in.down[0] && !in.down[1] && !in.down[2]) active = active_view = 0;
    memset(in.pressed, 0, sizeof in.pressed);
    memset(in.released, 0, sizeof in.released);
    in.wheel = 0;
    in.clicks = in.nkeys = in.ntrail = 0;
    in.text[0] = 0;
}

static void present(void)
{
    static VEC(CmdList) lists;
    lists.n = 0;
    stats.commands = 0;
    for (int i = 0; i < order.n; i++) {
        CmdVec *c = &order.v[i]->list[order.v[i]->cur];
        vec_push(&lists, ((CmdList){ c->v, c->n }));
        stats.commands += c->n;
    }
    if (everything) { damage.n = 0; changed(ui_window()); }
    everything = false;
    if (!damage.n) return;
    Damage d = damage;
    damage.n = 0;
    float area = 0;
    for (int i = 0; i < d.n; i++) area += (float)(d.v[i].x1 - d.v[i].x0) * (float)(d.v[i].y1 - d.v[i].y0);
    stats.area = area / ((float)win_w * (float)win_h);
    double t = clock_now();
    device_draw(&(Frame){ lists.v, lists.n, &d });
    stats.draw_ms = (clock_now() - t) * 1000;
    stats.frames++;
}

void ui_frame(bool draw)
{
    if (in_frame) { again = true; return; }     /* asked for from inside a view or a backend */
    in_frame = true;
    double t = clock_now();
    for (int i = 0; i < stack.n; i++)
        if (stack.v[i]->wake >= 0 && stack.v[i]->wake <= t) stack.v[i]->dirty = true;
    if (tip.id && tip.id != tip.shown && t - tip.since >= TIP_DELAY) { tip.shown = tip.id; layout_dirty = true; }
    for (int pass = 0; pass < 5; pass++) {
        u32 gen = atlas_generation(), tip_before = tip.id;
        again = false;
        place();
        for (int i = 0; i < order.n; i++) if (order.v[i]->dirty) run(order.v[i]);
        end_input();
        if (tip.id != tip_before) tip.since = t;
        if (tip.shown && tip.shown != tip.id) { tip.shown = 0; again = layout_dirty = true; }
        if (atlas_generation() != gen) ui_redraw_all();
        if (!again) break;
    }
    again = false;
    stats.build_ms = (clock_now() - t) * 1000;
    if (draw) present();
    in_frame = false;
}

double ui_next_event(void)
{
    double now = clock_now(), next = -1;
    for (int i = 0; i < stack.n; i++) {
        double w = stack.v[i]->wake;
        if (w >= 0 && (next < 0 || w - now < next)) next = fmax(0, w - now);
    }
    if (tip.id && tip.id != tip.shown) {
        double w = fmax(0, tip.since + TIP_DELAY - now);
        if (next < 0 || w < next) next = w;
    }
    return next;
}

/* ---- input ---- */

static void touch_hover(void)
{
    if (hover_view) ui_dirty(hover_view);
    if (active_view) ui_dirty(active_view);
}

void ui_mouse_move(float x, float y)
{
    if (in.inside && in.x == x && in.y == y) return;
    in.x = x;
    in.y = y;
    in.inside = true;
    touch_hover();
    if (active_view) return;
    for (int i = order.n - 1; i >= 0; i--)
        if (order.v[i]->id != TIP_VIEW && rect_has(rect_inset(order.v[i]->r, order.v[i]->margin), x, y)) { ui_dirty(order.v[i]->id); return; }
}

void ui_mouse_trail(float x, float y, float pressure, bool eraser)
{
    in.pressure = pressure;
    in.eraser = eraser;
    if (in.ntrail == COUNT(in.trail)) {         /* half of them say nearly the same */
        for (int i = 0; i < COUNT(in.trail) / 2; i++) in.trail[i] = in.trail[i * 2 + 1];
        in.ntrail /= 2;
    }
    in.trail[in.ntrail].x = x;
    in.trail[in.ntrail].y = y;
    in.trail[in.ntrail++].pressure = pressure;
}

void ui_mouse_leave(void)
{
    in.inside = false;
    tip.id = 0;
    touch_hover();
}

void ui_mouse_button(int b, bool down, int clicks)
{
    in.down[b] = down;
    if (down) { gesture++; in.pressed[b] = true; in.ntrail = 0; in.clicks = clicks; tip.id = 0; }
    else in.released[b] = true;
    ui_dirty_all();
}

void ui_mouse_wheel(float n) { in.wheel += n; touch_hover(); }
void ui_key(int vk) { if (in.nkeys < COUNT(in.keys)) in.keys[in.nkeys++] = vk; ui_dirty_all(); }

void ui_char(u32 cp)
{
    size_t n = strlen(in.text);
    if (n + 5 > sizeof in.text) return;
    in.text[n + (size_t)utf8_put(in.text + n, cp)] = 0;
    ui_dirty_all();
}

void ui_mods(bool shift, bool ctrl, bool alt)
{
    if (in.shift == shift && in.ctrl == ctrl && in.alt == alt) return;
    in.shift = shift;
    in.ctrl = ctrl;
    in.alt = alt;
    touch_hover();
}

void ui_cancel(void)
{
    memset(in.down, 0, sizeof in.down);
    active = active_view = 0;
    ui_dirty_all();
}

/* ---- for the views ---- */

u32 ui_id(const char *name, int n)
{
    u32 h = str_hash(name) ^ (running ? running->id * 2654435761u : 0) ^ (u32)n * 0x9E3779B1u;
    return h ? h : 1;
}

bool ui_over(Rect r)
{
    return running && running->id == hover_view && (in.inside || active) && rect_has(rect_and(r, clip_now()), in.x, in.y);
}

Act ui_act(u32 id, Rect r)
{
    Act a = { 0 };
    bool over = ui_over(r);
    a.hot = over && (!active || active == id);
    if (a.hot && in.pressed[MOUSE_LEFT]) {
        active = id;
        active_view = running->id;
        a.pressed = true;
        a.twice = in.clicks == 2;
        if (focus && focus != id) focus = 0;
    }
    a.menu = a.hot && in.released[MOUSE_RIGHT];
    a.held = active == id && in.down[MOUSE_LEFT];
    a.clicked = active == id && in.released[MOUSE_LEFT] && over;
    return a;
}

void ui_set_cursor(Cursor c) { if (running && running->id == hover_view) cursor = c; }
Cursor ui_cursor(void) { return cursor; }

void ui_tip(u32 id, Rect r, const char *text)
{
    if (active) return;
    tip.id = id;
    tip.r = r;
    str_copy(tip.text, sizeof tip.text, text);
}

u32 ui_active(void) { return active; }
void ui_grab(u32 id) { active = id; active_view = running->id; }
void ui_release(void) { active = active_view = 0; }
u32 ui_focus(void) { return focus; }
void ui_set_focus(u32 id) { focus = id; ui_dirty_all(); }
u32 ui_gesture(void) { return gesture; }
bool ui_typing(void) { return focus != 0; }

void ui_wake_after(double s)
{
    double at = clock_now() + s;
    if (running && (running->wake < 0 || at < running->wake)) running->wake = at;
}

bool ui_key_hit(int vk)
{
    for (int i = 0; i < in.nkeys; i++)
        if (in.keys[i] == vk) {
            memmove(in.keys + i, in.keys + i + 1, (size_t)(in.nkeys - i - 1) * sizeof *in.keys);
            in.nkeys--;
            return true;
        }
    return false;
}
