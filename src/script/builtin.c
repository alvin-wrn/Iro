#include "script/builtin.h"
#include "color/modes.h"
#include "platform/win.h"

static const char *const names[] = { "abs", "min", "max", "round", "floor", "ceil", "sqrt", "sin", "cos", "tan", "atan", "clamp", "random", "choose", "text", "number",
                                     "rgb", "hsl", "mix", "lighten", "darken", "saturate", "grey", "complement", "recolor", "print" };

bool builtin_is(const char *name)
{
    for (int i = 0; i < COUNT(names); i++) if (!strcmp(name, names[i])) return true;
    return false;
}

static int part(u32 c, int sh) { return (int)(c >> sh & 255); }
static u32 join(double r, double g, double b)
{
    double v[3] = { r, g, b };
    u32 o = 0;
    for (int i = 0; i < 3; i++) o = o << 8 | (u32)(fmin(255, fmax(0, v[i])) + .5);
    return o;
}

static bool finite_(Script *s, double n, Value *out)
{
    if (!isfinite(n)) return script_fail(s, "script.infinite", "");
    *out = v_number(n);
    return true;
}

static double operate(int op, double a, double b)
{
    switch (op) {
    case '+': return a + b;
    case '-': return a - b;
    case '*': return a * b;
    case '/': return a / b;
    case '%': return a - b * floor(a / b);
    default: return pow(a, b);
    }
}

bool builtin_operate(Script *s, int op, const Value *a, const Value *b, Value *out)
{
    char sign[3] = { (char)op, 0 };
    if (op >= OP_EQUAL) str_copy(sign, sizeof sign, op == OP_EQUAL ? "==" : op == OP_OTHER ? "!=" : op == OP_LEAST ? ">=" : "<=");
    if (op == OP_EQUAL || op == OP_OTHER) { *out = v_bool(v_same(a, b) == (op == OP_EQUAL)); return true; }
    if (op == '<' || op == '>' || op == OP_LEAST || op == OP_MOST) {
        double d;
        if (a->kind == V_NUMBER && b->kind == V_NUMBER) d = a->as.n < b->as.n ? -1 : a->as.n > b->as.n;
        else if (a->kind == V_TEXT && b->kind == V_TEXT) d = strcmp(a->as.s, b->as.s);
        else return script_fail(s, "script.operate", sign);
        *out = v_bool(op == '<' ? d < 0 : op == '>' ? d > 0 : op == OP_LEAST ? d >= 0 : d <= 0);
        return true;
    }
    if (op == '+' && (a->kind == V_TEXT || b->kind == V_TEXT)) {
        StrBuf t = { 0 };
        script_say(s, a, &t);
        script_say(s, b, &t);
        *out = v_text(script_arena(s), t.n ? t.s : "");
        sb_free(&t);
        return true;
    }
    if (op == '+' && a->kind == V_LIST && b->kind == V_LIST) {
        *out = v_list(script_arena(s));
        for (int i = 0; i < a->as.list->n; i++) v_push(out, a->as.list->v[i]);
        for (int i = 0, n = b->as.list->n; i < n; i++) v_push(out, b->as.list->v[i]);
        return true;
    }
    if (a->kind == V_NUMBER && b->kind == V_NUMBER) {
        if ((op == '/' || op == '%') && b->as.n == 0) return script_fail(s, "script.zero", "");
        return finite_(s, operate(op, a->as.n, b->as.n), out);
    }
    /* colours, channel by channel; two of them are multiplied as if they went from 0 to 1 */
    if (a->kind == V_COLOR && (b->kind == V_COLOR || b->kind == V_NUMBER) && strchr("+-*/", op) && !(op == '/' && (b->kind == V_COLOR || b->as.n == 0))) {
        double v[3];
        for (int i = 0; i < 3; i++) {
            int sh = 16 - 8 * i;
            v[i] = b->kind == V_NUMBER ? operate(op, part(a->as.color, sh), b->as.n) : operate(op, part(a->as.color, sh), part(b->as.color, sh)) / (op == '*' ? 255 : 1);
        }
        *out = v_color(join(v[0], v[1], v[2]));
        return true;
    }
    if (a->kind == V_NUMBER && b->kind == V_COLOR && (op == '*' || op == '+')) return builtin_operate(s, op, b, a, out);
    return script_fail(s, "script.operate", sign);
}

/* ---- colours ---- */

static void hsl_of(u32 c, float v[3]) { rgb_to_hsl(c, v, 0); }

static u32 mixed(u32 a, u32 b, double t)
{
    double v[3];
    t = fmin(1, fmax(0, t));
    for (int i = 0; i < 3; i++) { int sh = 16 - 8 * i; v[i] = part(a, sh) + (part(b, sh) - part(a, sh)) * t; }
    return join(v[0], v[1], v[2]);
}

static const char *const color_parts[] = { "red", "green", "blue", "hue", "saturation", "lightness" };

static int color_part(const char *name)
{
    for (int i = 0; i < COUNT(color_parts); i++) if (!strcmp(name, color_parts[i])) return i;
    return -1;
}

bool builtin_color_set(Script *s, u32 *color, const char *name, const Value *v)
{
    int k = color_part(name);
    double n;
    if (k < 0) return script_fail(s, "script.property", name);
    if (!script_number(s, v, name, &n)) return false;
    if (k < 3) {
        double c[3] = { part(*color, 16), part(*color, 8), part(*color, 0) };
        c[k] = n;
        *color = 0xFF000000u | join(c[0], c[1], c[2]);
        return true;
    }
    float h[3];
    hsl_of(*color, h);
    h[k - 3] = k == 3 ? (float)(n / 360 - floor(n / 360)) : (float)fmin(1, fmax(0, n / 100));
    *color = hsl_to_rgb(h);
    return true;
}

static int letters(const char *t) { int n = 0; for (; *t; t++) n += ((u8)*t & 0xC0) != 0x80; return n; }

bool builtin_get(Script *s, const Value *v, const char *name, Value *out)
{
    if (v->kind == V_COLOR) {
        int k = color_part(name);
        if (k < 0) return script_fail(s, "script.property", name);
        if (k < 3) { *out = v_number(part(v->as.color, 16 - 8 * k)); return true; }
        float h[3];
        hsl_of(v->as.color, h);
        *out = v_number(h[k - 3] * (k == 3 ? 360 : 100));
        return true;
    }
    if (!strcmp(name, "length") && (v->kind == V_TEXT || v->kind == V_LIST || v->kind == V_RANGE)) {
        *out = v_number(v->kind == V_TEXT ? letters(v->as.s) : v->kind == V_LIST ? v->as.list->n : range_count(v));
        return true;
    }
    if (v->kind == V_TEXT && (!strcmp(name, "upper") || !strcmp(name, "lower"))) {
        wchar_t *w = utf8_to_wide(v->as.s);
        if (*name == 'u') CharUpperW(w); else CharLowerW(w);
        char *t = wide_to_utf8(w);
        *out = v_text(script_arena(s), t);
        mem_free(t);
        mem_free(w);
        return true;
    }
    return script_fail(s, v->kind == V_NONE ? "script.nothing" : "script.property", name);
}

/* ---- functions ---- */

static double turn(double degrees) { return degrees * 3.14159265358979323846 / 180; }

bool builtin_call(Script *s, const char *f, const Value *arg, int n, Value *out)
{
    static bool sown;
    double v[4] = { 0 };
    /* how many numbers each takes, and what of the rest */
    static const struct { const char *name; int least, most; } plain[] = {
        { "abs", 1, 1 }, { "round", 1, 2 }, { "floor", 1, 1 }, { "ceil", 1, 1 }, { "sqrt", 1, 1 }, { "sin", 1, 1 }, { "cos", 1, 1 }, { "tan", 1, 1 }, { "atan", 1, 2 },
        { "clamp", 3, 3 }, { "random", 0, 2 }, { "rgb", 3, 3 }, { "hsl", 3, 3 },
    };
    for (int i = 0; i < COUNT(plain); i++) {
        if (strcmp(f, plain[i].name)) continue;
        if (n < plain[i].least || n > plain[i].most) return script_fail(s, "script.arguments", f);
        for (int k = 0; k < n; k++) if (!script_number(s, &arg[k], f, &v[k])) return false;
        if (!strcmp(f, "abs")) return finite_(s, fabs(v[0]), out);
        if (!strcmp(f, "round")) { double k = n > 1 ? pow(10, floor(v[1])) : 1; return finite_(s, floor(v[0] * k + .5) / k, out); }
        if (!strcmp(f, "floor")) return finite_(s, floor(v[0]), out);
        if (!strcmp(f, "ceil")) return finite_(s, ceil(v[0]), out);
        if (!strcmp(f, "sqrt")) return finite_(s, sqrt(v[0]), out);
        if (!strcmp(f, "sin")) return finite_(s, sin(turn(v[0])), out);
        if (!strcmp(f, "cos")) return finite_(s, cos(turn(v[0])), out);
        if (!strcmp(f, "tan")) return finite_(s, tan(turn(v[0])), out);
        if (!strcmp(f, "atan")) return finite_(s, (n > 1 ? atan2(v[0], v[1]) : atan(v[0])) / turn(1), out);
        if (!strcmp(f, "clamp")) return finite_(s, v[0] < v[1] ? v[1] : v[0] > v[2] ? v[2] : v[0], out);
        if (!strcmp(f, "random")) {
            if (!sown) { sown = true; srand(GetTickCount()); }
            double k = ((double)rand() * (RAND_MAX + 1.0) + rand()) / ((RAND_MAX + 1.0) * (RAND_MAX + 1.0));
            return finite_(s, n == 2 ? v[0] + (v[1] - v[0]) * k : n == 1 ? v[0] * k : k, out);
        }
        if (!strcmp(f, "rgb")) { *out = v_color(join(v[0], v[1], v[2])); return true; }
        float h[3] = { (float)(v[0] / 360 - floor(v[0] / 360)), (float)fmin(1, fmax(0, v[1] / 100)), (float)fmin(1, fmax(0, v[2] / 100)) };
        *out = v_color(hsl_to_rgb(h));
        return true;
    }
    if (!strcmp(f, "print")) return script_fail(s, "script.arguments", f);          /* that one is done where it is called */
    if (!strcmp(f, "min") || !strcmp(f, "max")) {
        const Value *from = arg;
        if (n == 1 && arg->kind == V_LIST) { from = arg->as.list->v; n = arg->as.list->n; }
        if (!n) return script_fail(s, "script.arguments", f);
        double best = 0, k;
        for (int i = 0; i < n; i++) {
            if (!script_number(s, &from[i], f, &k)) return false;
            if (!i || (f[1] == 'i' ? k < best : k > best)) best = k;
        }
        *out = v_number(best);
        return true;
    }
    if (!strcmp(f, "choose")) {
        if (n != 3) return script_fail(s, "script.arguments", f);
        *out = v_true(&arg[0]) ? arg[1] : arg[2];
        out->live = NULL;
        return true;
    }
    if (!strcmp(f, "text") || !strcmp(f, "number")) {
        if (n != 1) return script_fail(s, "script.arguments", f);
        StrBuf t = { 0 };
        script_say(s, arg, &t);
        bool ok = true;
        if (*f == 't') *out = v_text(script_arena(s), t.n ? t.s : "");
        else {
            char *end = NULL;
            double k = t.n ? strtod(t.s, &end) : 0;
            while (end && *end == ' ') end++;
            ok = end && end != t.s && !*end ? finite_(s, k, out) : script_fail(s, "script.need.number", f);
        }
        sb_free(&t);
        return ok;
    }
    /* what is left is of colours */
    if (!n || arg[0].kind != V_COLOR) return script_fail(s, "script.need.color", f);
    float h[3];
    hsl_of(arg[0].as.color, h);
    if (!strcmp(f, "complement")) {
        if (n != 1) return script_fail(s, "script.arguments", f);
        h[0] = h[0] < .5f ? h[0] + .5f : h[0] - .5f;
        *out = v_color(hsl_to_rgb(h));
        return true;
    }
    if (!strcmp(f, "grey")) {
        if (n != 1) return script_fail(s, "script.arguments", f);
        double k = .299 * part(arg->as.color, 16) + .587 * part(arg->as.color, 8) + .114 * part(arg->as.color, 0);
        *out = v_color(join(k, k, k));
        return true;
    }
    if (!strcmp(f, "mix")) {
        double t = .5;
        if (n < 2 || n > 3) return script_fail(s, "script.arguments", f);
        if (arg[1].kind != V_COLOR) return script_fail(s, "script.need.color", f);
        if (n > 2 && !script_number(s, &arg[2], f, &t)) return false;
        *out = v_color(mixed(arg[0].as.color, arg[1].as.color, t));
        return true;
    }
    if (!strcmp(f, "recolor")) {
        const char *which;
        u32 c = arg[0].as.color;
        if (n != 3) return script_fail(s, "script.arguments", f);
        if (!script_text(s, &arg[1], f, &which) || !builtin_color_set(s, &c, which, &arg[2])) return false;
        *out = v_color(c);
        return true;
    }
    double by;
    if (n != 2) return script_fail(s, "script.arguments", f);
    if (!script_number(s, &arg[1], f, &by)) return false;
    if (!strcmp(f, "saturate")) h[1] = (float)fmin(1, fmax(0, h[1] + by));
    else h[2] = (float)fmin(1, fmax(0, h[2] + (*f == 'l' ? by : -by)));
    *out = v_color(hsl_to_rgb(h));
    return true;
}
