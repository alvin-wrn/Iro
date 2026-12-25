/* A project of 600 layers, in groups and with guides: what is done all the time has to be instant. */
#include "doc/compose.h"
#include "doc/edit.h"
#include "doc/paint.h"
#include "files/project_file.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "platform/fs.h"
#include "test.h"

enum { LAYERS = 600, GROUPS = 60, GUIDES = 100, W_ = 1920, H_ = 1080 };

static void nothing(void) { }
static void changed(bool structure) { (void)structure; }
static void refused(const char *why) { printf("refused %s\n", why); CHECK(false); }
static int missing;

/* The blocks are the same for many layers, so that the test does not need gigabytes. */
static Project *make(bool full)
{
    Block *b[6];
    u32 seed = 5;
    for (int i = 0; i < 6; i++) {
        b[i] = block_new();
        for (int k = 0; k < TILE * TILE; k++) {
            seed = seed * 1664525 + 1013904223;
            u32 a = i * 40 + (u32)(k % TILE) / 8, c = a * (seed >> 24) / 255;
            b[i]->px[k] = a << 24 | c << 16 | (a - c) << 8 | c / 2;
        }
    }
    Project *p = project_new("Heavy", CM_RGB, PRINT_COATED, 72, UNIT_PX);
    Canvas *c = canvas_make("Heavy", W_, H_, 0xFFFFFFFF, "Layer 1");
    for (int i = 1; i < LAYERS; i++) {
        Layer l = { .id = doc_new_id(), .store = store_new(0, 0, c->tw, c->th), .opacity = 60 + i % 41 };
        snprintf(l.name, sizeof l.name, "Layer %d", i + 1);
        if (i % 25 == 7) l.blend = i % 2 ? BLEND_MULTIPLY : BLEND_SCREEN;
        vec_push(&c->layer, l);
    }
    for (int i = 0; i < LAYERS; i++) for (int t = 0; t < c->tw * c->th; t++) if (full || (t * 7 + i * 13) % 20 == 0) c->layer.v[i].store->at[t] = block_ref(b[(i + t) % 6]);
    for (int i = 0; i < 6; i++) block_free(b[i]);
    for (int i = 0; i < GUIDES; i++) { Guide g = guide_line(i * 19, 50, i % 2 ? 90 : i); g.id = doc_new_id(); vec_push(&c->guide, g); }
    nest_arrange(c);
    for (int g = 0; g < GROUPS; g++) {
        u32 id[10];
        for (int i = 0; i < 9; i++) id[i] = c->layer.v[g * 10 + i].id;
        id[9] = c->guide.v[g].id;
        nest_group(c, doc_new_id(), "Group", id, 10);
        nest_arrange(c);
    }
    c->active = LAYERS / 2;
    project_add(p, c, 0);
    return p;
}

static const Canvas *now(void) { paint_wait(); jobs_drain_ui(); return project_canvas(); }

/* Is what is on the screen what comes from putting all the layers together again? */
static bool as_new(void)
{
    static u32 px[TILE * TILE];
    static const int whole[4] = { 0, 0, TILE, TILE };
    const Canvas *c = now();
    bool same = true;
    for (int i = 0; i < c->surface->n; i++) {
        const Tile *t = &c->surface->tiles[i];
        same &= t->rev == t->made;
        if (!t->px) continue;
        compose_box(c, i % c->tw, i / c->tw, whole, px, true, CM_RGB, PRINT_COATED);
        same &= !memcmp(px, t->px, sizeof px);
    }
    return same;
}

/* While something is dragged it may be off by a little; how much, at most, in any channel. */
static int off_by(void)
{
    static u32 px[TILE * TILE];
    static const int whole[4] = { 0, 0, TILE, TILE };
    const Canvas *c = now();
    int worst = 0, n = c->surface->n;
    /* all of them at once: soon they will be made again */
    u32 *all = mem_alloc((size_t)n * sizeof px);
    for (int i = 0; i < n; i++) if (c->surface->tiles[i].px) memcpy(all + (size_t)i * TILE * TILE, c->surface->tiles[i].px, sizeof px);
    for (int i = 0; i < n; i++) {
        const u32 *was = all + (size_t)i * TILE * TILE;
        if (!c->surface->tiles[i].px) continue;
        compose_box(c, i % c->tw, i / c->tw, whole, px, true, CM_RGB, PRINT_COATED);
        for (int k = 0; k < TILE * TILE; k++) for (int sh = 0; sh < 32; sh += 8) worst = imax(worst, abs((int)(px[k] >> sh & 255) - (int)(was[k] >> sh & 255)));
    }
    mem_free(all);
    return worst;
}

/* The fast way of joining two rows gives what the slow one does. */
static void rows(void)
{
    enum { N = 1031 };
    static u32 a[N], b[N], c[N];
    u32 seed = 9;
    for (int m = 0; m < BLEND_COUNT; m++) for (int k = 0; k < 40; k++) {
        for (int i = 0; i < N * 2; i++) {
            u32 r[4], v = 0;
            for (int j = 0; j < 4; j++) { seed = seed * 1664525 + 1013904223; r[j] = seed >> 24; }
            u32 alpha = r[3] < 40 ? 0 : r[3] > 210 ? 255 : r[3];
            for (int j = 0; j < 3; j++) v |= r[j] * alpha / 255 << 8 * j;
            (i < N ? a : b)[i % N] = v | alpha << 24;
        }
        memcpy(c, a, sizeof c);
        u32 opacity = k < 10 ? 255 : (u32)k * 6;
        blend_row(a, b, N - k, (Blend)m, opacity);
        blend_row_plain(c, b, N - k, (Blend)m, opacity);
        CHECK(!memcmp(a, c, sizeof a));
    }
}

static double timed(Edit e)
{
    double t = clock_now();
    edit_do(e);
    paint_wait();
    t = clock_now() - t;
    now();
    return t * 1000;
}

static void all_of_it(bool full)
{
    double t = clock_now(), worst = 0, sum = 0;
    paint_open(make(full));
    const Canvas *c = now();
    /* everything is on the screen, and also the miniatures of the ones that fit in the list */
    for (int i = 0; i < c->surface->n; i++) InterlockedExchange(&c->surface->tiles[i].want, 1);
    for (int i = 0; i < 20; i++) InterlockedExchange(&c->layer.v[LAYERS / 2 + i].store->thumb.want, 1);
    t = clock_now();
    paint_show();
    now();
    double first = (clock_now() - t) * 1000;
    const Brush b = { 0xFFE03020, 100, .5f, 1, 1, .1f, false, false, false };
    paint_begin(&b);
    paint_to(300, 300);
    for (int i = 1; i <= 40; i++) {
        t = clock_now();
        paint_to(300 + i * 12.f, 300 + i * 5.f);
        paint_wait();
        t = (clock_now() - t) * 1000;
        if (i > 1) { worst = fmax(worst, t); sum += t; }
    }
    t = clock_now();
    paint_end();
    now();
    double end = (clock_now() - t) * 1000, move = 0;
    CHECK(as_new());
    c = now();
    u32 id = canvas_layer(c)->id;
    for (int i = 1; i <= 5; i++) move += timed((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = id, .a = i * 7, .b = i * 3, .gesture = 77 }) / 5;
    double again = timed((Edit){ .kind = EDIT_LAYER_SHIFT, .layer = id, .a = 50, .b = 30, .gesture = 77 });
    int off = off_by();
    CHECK(off <= 8);
    bool right = false;
    for (int i = 0; i < 100 && !right; i++) { Sleep(20); right = as_new(); }
    CHECK(right);               /* once it is still, to the last bit */
    double opacity = 0;
    for (int i = 1; i <= 5; i++) opacity += timed((Edit){ .kind = EDIT_LAYER_OPACITY, .layer = id, .a = 90 - i, .gesture = 78 }) / 5;
    double order = timed((Edit){ .kind = EDIT_NODE_MOVE, .node = id, .up = 0, .before = c->tree.v[0].id });
    right = false;
    for (int i = 0; i < 100 && !right; i++) { Sleep(20); right = as_new(); }
    CHECK(right);
    double choose = timed((Edit){ .kind = EDIT_LAYER_CHOOSE, .layer = now()->layer.v[10].id });
    double name = timed((Edit){ .kind = EDIT_NODE_NAME, .node = now()->layer.v[10].id, .text = "Another" });
    double hide = timed((Edit){ .kind = EDIT_NODE_HIDDEN, .node = now()->group.v[30].id, .a = 1 });
    CHECK(as_new());
    double add = timed((Edit){ .kind = EDIT_LAYER_ADD, .text = "Layer" });
    t = clock_now();
    for (int i = 0; i < 10; i++) { paint_undo(); paint_wait(); }
    double undo = (clock_now() - t) * 100;
    CHECK(as_new());
    printf("%s: first %.1f, stroke %.2f (worst %.2f, end %.1f), move %.1f (then %.1f, off by %d), opacity %.1f, reorder %.1f, choose %.2f, rename %.2f, hide group %.1f, add %.2f, undo %.1f ms\n",
           full ? "full  " : "sparse", first, sum / 39, worst, end, move, again, off, opacity, order, choose, name, hide, add, undo);
    /* far from what it takes, for machines much slower than any that would open this */
    CHECK(sum / 39 < (full ? 100 : 16) && move < (full ? 1500 : 100) && choose < 16 && name < 16);
}

static void files(void)
{
    char temp[MAX_PATH], file[MAX_PATH + 64];
    const char *why = NULL;
    GetTempPathA(sizeof temp, temp);
    const char *keep = getenv("IRO_HEAVY");
    snprintf(file, sizeof file, "%siro-heavy-%lu.iro", temp, GetCurrentProcessId());
    if (keep) snprintf(file, sizeof file, "%s", keep);
    Project *p = make(false);
    double t = clock_now();
    CHECK(project_save(p, file, &missing));
    double a = clock_now();
    Project *q = project_load(file, &why);
    double b = clock_now();
    CHECK(q && q->canvas.v[0]->layer.n == LAYERS && q->canvas.v[0]->group.n == GROUPS && q->canvas.v[0]->tree.n == LAYERS + GROUPS + GUIDES);
    printf("saved in %.0f ms, opened in %.0f ms\n", (a - t) * 1000, (b - a) * 1000);
    project_free(q);
    project_free(p);
    if (!keep) fs_remove(file);
}

int main(void)
{
    jobs_start(nothing);
    paint_start(&(PaintEvents){ changed, refused });
    rows();
    all_of_it(false);
    all_of_it(true);
    files();
    paint_stop();
    jobs_stop();
    return REPORT("heavy");
}
