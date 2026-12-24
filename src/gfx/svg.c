#include "gfx/svg.h"
#include "core/str.h"

#define MAX_NEST 16
#define MAX_CLASSES 32

typedef struct { bool fill, stroke; float width; u32 color; } Style;
typedef struct { char name[32]; char body[200]; } Class;

typedef struct {
    const char *p, *end;
    Class classes[MAX_CLASSES];
    int nclasses;
    Style stack[MAX_NEST];
    int depth;
} Svg;

/* Finds name="value" inside a tag. */
static bool attr(const char *tag, const char *end, const char *name, char *out, size_t cap)
{
    size_t n = strlen(name);
    for (const char *p = tag; p + n + 1 < end; p++) {
        if (*p == '"' || *p == '\'') {          /* never look inside values */
            char q = *p++;
            while (p < end && *p != q) p++;
            continue;
        }
        if (memcmp(p, name, n) || !(p > tag && (u8)p[-1] <= ' ')) continue;
        const char *v = p + n;
        while (v < end && (u8)*v <= ' ') v++;
        if (v >= end || *v != '=') continue;
        for (v++; v < end && (u8)*v <= ' '; v++) {}
        if (v >= end || (*v != '"' && *v != '\'')) continue;
        const char *stop = memchr(v + 1, *v, (size_t)(end - v - 1));
        if (!stop) return false;
        size_t len = (size_t)(stop - v - 1);
        if (len >= cap) return false;
        memcpy(out, v + 1, len);
        out[len] = 0;
        return true;
    }
    return false;
}

static float num(const char *tag, const char *end, const char *name, float def)
{
    char b[64];
    return attr(tag, end, name, b, sizeof b) ? (float)atof(b) : def;
}

static void property(Style *s, const char *name, const char *v)
{
    u32 c;
    if (!strcmp(name, "fill") || !strcmp(name, "stroke")) {
        bool on = strcmp(v, "none") != 0;
        if (name[0] == 'f') s->fill = on; else s->stroke = on;
        if (on && *v == '#' && parse_hex_color(v, &c)) s->color = c;
    } else if (!strcmp(name, "stroke-width")) s->width = (float)atof(v);
}

static void declarations(Style *s, const char *css)
{
    while (*css) {
        char name[32], val[64];
        int n = 0, m = 0;
        while (*css && strchr(" \t\r\n;", *css)) css++;
        for (; *css && *css != ':' && *css != ';'; css++) if ((u8)*css > ' ' && n < 31) name[n++] = *css;
        if (*css == ':') css++;
        for (; *css && *css != ';'; css++) if ((u8)*css > ' ' && m < 63) val[m++] = *css;
        name[n] = val[m] = 0;
        if (n) property(s, name, val);
    }
}

static void read_classes(Svg *s, const char *p, const char *end)
{
    while (p < end && s->nclasses < MAX_CLASSES) {
        const char *open = memchr(p, '{', (size_t)(end - p));
        const char *close = open ? memchr(open, '}', (size_t)(end - open)) : NULL;
        if (!close) return;
        const char *dot = memchr(p, '.', (size_t)(open - p));
        if (dot) {
            Class *c = &s->classes[s->nclasses];
            size_t n = 0, len = (size_t)(close - open - 1);
            for (dot++; dot < open && (u8)*dot > ' ' && *dot != ',' && n < sizeof c->name - 1; dot++) c->name[n++] = *dot;
            if (len < sizeof c->body) {
                memcpy(c->body, open + 1, len);
                s->nclasses++;
            }
        }
        p = close + 1;
    }
}

static Style style_of(Svg *s, const char *tag, const char *end)
{
    Style st = s->stack[s->depth];
    char b[256];
    static const char *names[] = { "fill", "stroke", "stroke-width" };
    for (int i = 0; i < 3; i++) if (attr(tag, end, names[i], b, sizeof b)) property(&st, names[i], b);
    if (attr(tag, end, "class", b, sizeof b))
        for (int i = 0; i < s->nclasses; i++) if (!strcmp(s->classes[i].name, b)) declarations(&st, s->classes[i].body);
    if (attr(tag, end, "style", b, sizeof b)) declarations(&st, b);
    return st;
}

static void ellipse(Path *p, float cx, float cy, float rx, float ry)
{
    path_move(p, cx - rx, cy);
    path_arc(p, rx, ry, 0, false, true, cx + rx, cy);
    path_arc(p, rx, ry, 0, false, true, cx - rx, cy);
    path_close(p);
}

static bool shape(Path *p, const char *name, const char *tag, const char *end)
{
    if (!strcmp(name, "path") || !strncmp(name, "poly", 4)) {
        bool poly = name[1] == 'o';
        size_t cap = (size_t)(end - tag) + 2;
        char *d = mem_alloc(cap);
        bool ok = false;
        if (poly) {
            d[0] = 'M';
            ok = attr(tag, end, "points", d + 1, cap - 1);
        } else ok = attr(tag, end, "d", d, cap);
        if (ok) path_svg(p, d);
        if (ok && !strcmp(name, "polygon")) path_close(p);
        mem_free(d);
        return ok;
    }
    if (!strcmp(name, "circle") || !strcmp(name, "ellipse")) {
        float r = num(tag, end, "r", 0);
        ellipse(p, num(tag, end, "cx", 0), num(tag, end, "cy", 0), num(tag, end, "rx", r), num(tag, end, "ry", r));
        return true;
    }
    if (!strcmp(name, "line")) {
        path_move(p, num(tag, end, "x1", 0), num(tag, end, "y1", 0));
        path_line(p, num(tag, end, "x2", 0), num(tag, end, "y2", 0));
        return true;
    }
    if (!strcmp(name, "rect")) {
        float x = num(tag, end, "x", 0), y = num(tag, end, "y", 0), w = num(tag, end, "width", 0), h = num(tag, end, "height", 0);
        float r = fmin2(num(tag, end, "rx", 0), fmin2(w, h) / 2);
        path_move(p, x + r, y);
        path_line(p, x + w - r, y);
        if (r > 0) path_arc(p, r, r, 0, false, true, x + w, y + r);
        path_line(p, x + w, y + h - r);
        if (r > 0) path_arc(p, r, r, 0, false, true, x + w - r, y + h);
        path_line(p, x + r, y + h);
        if (r > 0) path_arc(p, r, r, 0, false, true, x, y + h - r);
        path_line(p, x, y + r);
        if (r > 0) path_arc(p, r, r, 0, false, true, x + r, y);
        path_close(p);
        return true;
    }
    return false;
}

bool svg_mask(const char *text, size_t n, Mask m, u32 *color)
{
    Svg *s = mem_alloc(sizeof *s);
    Path path = { 0 };
    float vx = 0, vy = 0, vw = 0, vh = 0, scale = 1, dx = 0, dy = 0;
    u32 first = 0;
    s->p = text;
    s->end = text + n;
    s->stack[0] = (Style){ true, false, 1, 0 };
    while (s->p < s->end) {
        const char *lt = memchr(s->p, '<', (size_t)(s->end - s->p));
        if (!lt || lt + 1 >= s->end) break;
        if (s->end - lt > 4 && !memcmp(lt, "<!--", 4)) {
            const char *e = lt + 4;
            while (e + 3 <= s->end && memcmp(e, "-->", 3)) e++;
            s->p = e + 3;
            continue;
        }
        const char *gt = lt + 1;
        for (char q = 0; gt < s->end && (q || *gt != '>'); gt++) {
            if (q) { if (*gt == q) q = 0; }
            else if (*gt == '"' || *gt == '\'') q = *gt;
        }
        s->p = gt + 1;
        if (gt >= s->end) break;
        bool closing = lt[1] == '/', single = gt[-1] == '/';
        char name[24] = { 0 };
        const char *c = lt + (closing ? 2 : 1);
        for (int i = 0; c < gt && (u8)*c > ' ' && *c != '/' && i < 23; c++) name[i++] = *c;

        if (!strcmp(name, "g")) {
            if (closing) s->depth = imax(0, s->depth - 1);
            else if (!single && s->depth + 1 < MAX_NEST) { Style st = style_of(s, c, gt); s->stack[++s->depth] = st; }
        } else if (closing) {
            continue;
        } else if (!strcmp(name, "style")) {
            const char *e = s->p;
            while (e < s->end && *e != '<') e++;
            read_classes(s, s->p, e);
            s->p = e;
        } else if (!strcmp(name, "svg")) {
            char b[96];
            vw = num(c, gt, "width", 0);
            vh = num(c, gt, "height", 0);
            if (attr(c, gt, "viewBox", b, sizeof b)) sscanf(b, "%f%*[ ,]%f%*[ ,]%f%*[ ,]%f", &vx, &vy, &vw, &vh);
            if (vw <= 0 || vh <= 0) break;
            scale = fmin2((float)m.w / vw, (float)m.h / vh);
            dx = ((float)m.w - vw * scale) / 2 - vx * scale;
            dy = ((float)m.h - vh * scale) / 2 - vy * scale;
            s->stack[0] = style_of(s, c, gt);
        } else if (vw > 0) {
            path_reset(&path, .1f / scale);
            if (!shape(&path, name, c, gt)) continue;
            Style st = style_of(s, c, gt);
            if (!first) first = st.color;
            if (st.fill) raster_fill(&path, scale, scale, dx, dy, m);
            if (st.stroke && st.width > 0) raster_stroke(&path, st.width * scale, scale, scale, dx, dy, m);
        }
    }
    path_free(&path);
    mem_free(s);
    if (color) *color = first;
    return vw > 0;
}
