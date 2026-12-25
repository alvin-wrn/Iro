/* The language, without a document: a host with two things to give and to follow. */
#include "script/script.h"
#include "test.h"

/* Thing 1 has numbers called a to z; thing 2 too. Formulas are kept, and worked out each time they are read. */
static double value[3][26];
static char formula[3][26][200];
static struct { u32 id; char name[32], f[200]; } param[20];
static int params;
static u32 ids = 100;

static bool name_(Script *s, const char *n, Value *out)
{
    (void)s;
    if (!strcmp(n, "doc")) { *out = v_thing(1, 1, 0); return true; }
    if (!strcmp(n, "keep") || !strcmp(n, "forget") || !strcmp(n, "count")) { *out = (Value){ .kind = V_FUNCTION, .as.name = n }; return true; }
    if (!strcmp(n, "other")) { *out = v_thing(1, 2, 0); return true; }
    return false;
}
static bool find_(Script *s, u32 id, Value *out)
{
    if (id == 1 || id == 2) { *out = v_thing(1, id, 0); return true; }
    for (int i = 0; i < params; i++) if (param[i].id == id) return script_formula(s, param[i].f, out);
    return false;
}
static bool get_(Script *s, Thing t, const char *n, Value *out)
{
    static int deep;
    if (n[1] || *n < 'a' || *n > 'z') return false;
    if (formula[t.id][*n - 'a'][0]) {
        if (deep > 20) return script_fail(s, "script.cycle", n);
        deep++;
        bool ok = script_formula(s, formula[t.id][*n - 'a'], out);
        deep--;
        return ok;
    }
    *out = v_number(value[t.id][*n - 'a']);
    return true;
}
static bool set_(Script *s, Thing t, const char *n, const Value *v, const char *f)
{
    if (n[1] || *n < 'a' || *n > 'z' || !script_number(s, v, n, &value[t.id][*n - 'a'])) return false;
    snprintf(formula[t.id][*n - 'a'], 200, "%s", f ? f : "");
    Value now;
    return !f || get_(s, t, n, &now);
}
static const char *formula_(Script *s, Thing t, const char *n) { (void)s; return formula[t.id][*n - 'a'][0] ? formula[t.id][*n - 'a'] : NULL; }
static double count_(Script *s, Thing t) { (void)s; (void)t; return -1; }
static bool at_(Script *s, Thing t, const Value *i, Value *o) { (void)s; (void)t; (void)i; (void)o; return false; }
static bool put_(Script *s, Thing t, const Value *i, const Value *v) { (void)s; (void)t; (void)i; (void)v; return false; }
static bool call_(Script *s, const Thing *on, const char *n, const Value *a, int k, Value *o)
{
    const char *name;
    (void)on; (void)o;
    if (!strcmp(n, "keep")) return k == 2 && script_text(s, a, n, &name) && script_keep(s, name, a[1]);
    if (!strcmp(n, "forget")) return k == 1 && script_text(s, a, n, &name) && script_forget(s, name);
    const Value *v = script_labelled(a, k, "by");
    *o = v_number((v ? v->as.n : 1) * script_plain(a, k));
    return true;
}
static void say_(Script *s, Thing t, StrBuf *o) { (void)s; sb_printf(o, "thing %u", t.id); }
static u32 new_id(Script *s) { (void)s; return ids++; }
static bool shared_(Script *s, int i, u32 *id, const char **n, const char **f) { (void)s; if (i >= params) return false; *id = param[i].id; *n = param[i].name; *f = param[i].f; return true; }
static void share_(Script *s, u32 id, const char *n, const char *f)
{
    int i = 0;
    (void)s;
    while (i < params && param[i].id != id) i++;
    if (!f) { if (i < params) param[i] = param[--params]; return; }
    if (i == params) params++;
    param[i].id = id;
    snprintf(param[i].name, 32, "%s", n);
    snprintf(param[i].f, 200, "%s", f);
}
static bool uses_(Script *s, u32 id)
{
    char w[16];
    (void)s;
    snprintf(w, sizeof w, "@%u", id);
    for (int t = 1; t < 3; t++) for (int i = 0; i < 26; i++) { const char *p = strstr(formula[t][i], w); if (p && !(p[strlen(w)] >= '0' && p[strlen(w)] <= '9')) return true; }
    return false;
}
static const char *by;
static u32 gone;
static bool same_(u32 id, void *u, StrBuf *o) { (void)u; sb_printf(o, "@%u", id); return true; }
static void replace_(Script *s, u32 id, const char *f)
{
    char w[16];
    (void)s;
    by = f;
    gone = id;
    int n = snprintf(w, sizeof w, "@%u", id);
    for (int t = 1; t < 3; t++) for (int i = 0; i < 26; i++) {
        char *p = strstr(formula[t][i], w), out[200];
        if (!p) continue;
        snprintf(out, sizeof out, "%.*s(%s)%s", (int)(p - formula[t][i]), formula[t][i], f, p + n);
        snprintf(formula[t][i], 200, "%s", out);
    }
}

static const ScriptHost host = { NULL, name_, find_, get_, set_, formula_, count_, at_, put_, call_, say_, new_id, shared_, share_, uses_, replace_ };
static ScriptEnv env;
static ScriptError err;

static void clean(void)
{
    script_env_free(&env);
    memset(value, 0, sizeof value);
    memset(formula, 0, sizeof formula);
    params = 0;
}

static bool gives(const char *text, const char *want)
{
    StrBuf o = { 0 };
    bool ok = script_run(&env, &host, text, &o, &err, NULL), same = ok && o.n && !strncmp(o.s, want, strlen(want)) && !strcmp(o.s + strlen(want), "\n");
    if (!same) printf("script   \"%s\" gives %s%s\n", text, o.n ? o.s : "nothing ", ok ? "" : err.why);
    sb_free(&o);
    return same;
}
static bool fails(const char *text, const char *why, int line)
{
    StrBuf o = { 0 };
    /* the host leaves its own as it was */
    static double v[3][26];
    static char f[3][26][200];
    memcpy(v, value, sizeof v);
    memcpy(f, formula, sizeof f);
    bool ok = !script_run(&env, &host, text, &o, &err, NULL) && !strcmp(err.why, why) && err.line == line;
    memcpy(value, v, sizeof v);
    memcpy(formula, f, sizeof f);
    if (!ok) printf("script   \"%s\" fails with %s in %d\n", text, err.why, err.line);
    sb_free(&o);
    return ok;
}

static void values(void)
{
    CHECK(gives("1 + 2*3", "7") && gives("(1 + 2) * 3", "9") && gives("-2^2", "-4") && gives("2^3^2", "512") && gives("7 % 4", "3") && gives("-1 % 4", "3"));
    CHECK(gives(".5*10", "5") && gives("1e3", "1000") && gives("30%", "0.3") && gives("200 * 30%", "60") && gives("10 %3", "1"));
    CHECK(gives("0 ... 5", "0 ... 5") && gives("(0 ... 5).length", "6") && gives("(0...5)[2]", "2") && gives("(5...0)[1]", "4") && gives("(0 ... 1 by .25).length", "5"));
    CHECK(gives("[1, 2, [3]]", "[1, 2, [3]]") && gives("[1,2,3][-1]", "3") && gives("[1,2].length", "2") && gives("[1] + [2]", "[1, 2]"));
    CHECK(gives("\"a\\n'b\" + 1", "a\n'b1") && gives("`x ${1 + 1} y ${`in ${3}`}`", "x 2 y in 3") && gives("'a\xC3\xB1o'.length", "3") && gives("\"\xC3\xB1\".upper", "\xC3\x91"));
    CHECK(gives("1 < 2 and not 3 == 4", "true") && gives("1 > 2 or 5", "5") && gives("choose(1 > 2, 'a', 'b')", "b") && gives("not not 1", "true"));
    CHECK(gives("min(3, 1, 2)", "1") && gives("max([3, 1])", "3") && gives("round(2.345, 2)", "2.35") && gives("round(sin(30), 6)", "0.5") && gives("clamp(9, 0, 5)", "5"));
    CHECK(gives("mix(#000, #ffffff, 50%)", "#808080") && gives("#ff0000.hue", "0") && gives("complement(#ff0000)", "#00ffff") && gives("lighten(#800000, 10%).lightness > 30", "true"));
    CHECK(gives("#102030 + #010101", "#112131") && gives("#204060 * 2", "#4080c0") && gives("#fff * #808080", "#808080") && gives("rgb(255, 0, 300)", "#ff00ff"));
    CHECK(gives("c = #ff0000\nc.green = 255\nc", "#ffff00") && gives("l = [1, 2]\nl[0] = 5\nl.add(7)\nl", "[5, 2, 7]"));
    CHECK(gives("t = 0\neach i in 1 ... 4\n  if i == 2\n    t = t! + 10\n  else if i == 3\n    t = t! + 100\n  else\n    t = t! + i\n// end\nt", "115"));
    CHECK(gives("x = 0 ... 2\ns = ''\neach x\n\ts = `${s!}${x}`\n\n\ts = (s + ',')!\ns + x.length", "0,1,2,3"));
    CHECK(gives("a = b = 3\na + b", "6") && gives("max(1,\n   2)", "2") && gives("print('a', 1)", "a 1"));
}

static void wrong(void)
{
    CHECK(fails("1 +", "script.more", 1) && fails("a = 1\nb = )", "script.unexpected", 2) && fails("nothere", "script.unknown", 1) && fails("1 / 0", "script.zero", 1));
    CHECK(fails("each i in 0...1\nprint(1)", "script.empty", 2) && fails("  a = 1\n b = 2", "script.indent", 2) && fails("\"abc", "script.quote", 1) && fails("#12", "script.color", 1));
    CHECK(fails("1 = 2", "script.target", 1) && fails("[1][4]", "script.index", 1) && fails("1 + [2]", "script.operate", 1) && fails("sqrt('a')", "script.need.number", 1));
    CHECK(fails("doc.q1 = 2", "script.property", 1) && fails("3()", "script.not.function", 1) && fails("sqrt()", "script.arguments", 1) && fails("sqrt(-1)", "script.infinite", 1));
    CHECK(fails("`a ${`", "script.quote", 1) && fails("`a\nb ${1 +}`", "script.more", 2) && fails("12abc", "script.number", 1) && fails("doc = 3", "script.reserved", 1) && fails("a ? b", "script.sign", 1));
    char deep[2100];
    memset(deep, '(', sizeof deep - 1);
    deep[sizeof deep - 1] = 0;
    CHECK(fails(deep, "script.deep", 1));
    volatile bool stop = true;
    StrBuf o = { 0 };
    CHECK(!script_run(&env, &host, "each i in 0 ... 1e15\n  i", &o, &err, &stop) && !strcmp(err.why, "script.stopped"));
    sb_free(&o);
}

static void follows(void)
{
    clean();
    value[1]['w' - 'a'] = 100;
    /* from a property, through variables, to another property */
    CHECK(gives("a = doc.w\nb = a\nc = b!\nother.x = .5*b\nother.x", "50"));
    value[1]['w' - 'a'] = 300;
    CHECK(gives("[a, b, c, other.x]", "[300, 300, 100, 150]"));
    /* b follows a and not what a was */
    CHECK(gives("a = 10\n[a, b, c, other.x]", "[10, 10, 100, 5]"));
    CHECK(params == 2 && gives("a = a! + 1\na = (a + 1)!\n[a, b, other.x]", "[12, 12, 6]"));
    CHECK(gives("other.x = 7\na = 1\nother.x", "7") && !formula[2]['x' - 'a'][0]);
    /* only what it is now */
    CHECK(gives("other.y = doc.w!\nother.z = (doc.w + a)!\n[other.y, other.z]", "[300, 301]") && !formula[2]['y' - 'a'][0] && !formula[2]['z' - 'a'][0]);
    /* on itself, there is no way; and nothing is left half done */
    CHECK(fails("a = 5\na = a + 1", "script.cycle", 2) && fails("a += 1", "script.compound", 1) && fails("other.x = 3\nother.x = other.x + 1", "script.cycle", 2) && gives("[a, other.x]", "[1, 7]"));
    CHECK(fails("l = [1]\nl.add(l.length)", "script.cycle", 2) && gives("l = [1]\nl.add(l.length!)\nl", "[1, 1]"));
    CHECK(gives("k = doc.w * 2\nother.y = k + 2\nother.y", "602"));
    value[1]['w' - 'a'] = 10;
    CHECK(gives("other.y", "22"));
    /* around */
    CHECK(fails("p = 1\nq = p\np = q", "script.cycle", 3));
    clean();
    CHECK(fails("doc.a = other.a\nother.a = doc.a", "script.cycle", 2));
    /* lists and colours, part by part */
    clean();
    value[1]['w' - 'a'] = 5;
    CHECK(gives("l = [doc.w, 2]\nm = l\nl.add(doc.w * 2)\nl[1] = 7\nm", "[5, 7, 10]"));
    CHECK(gives("c = rgb(doc.w, 0, 0)\nd = c\nc.green = doc.w + 1\nc.green = doc.w + 2\nc.blue = 9\nd", "#050709"));
    value[1]['w' - 'a'] = 6;
    CHECK(gives("m", "[6, 7, 12]") && gives("d", "#060809"));
    /* text and colours follow too, and formulas say the same once written */
    clean();
    value[1]['w' - 'a'] = 5;
    CHECK(gives("t = `is \\\"${doc.w - (1 - 2)}\\\" $`\nt", "is \"6\" $"));
    value[1]['w' - 'a'] = 6;
    CHECK(gives("t", "is \"7\" $"));
    CHECK(gives("other.a = -(doc.w - (2 - 1)) ^ 2 / (4 / 2) * choose(doc.w > 3 and not false, 2, 3)\nother.a", "-25") && gives("other.a", "-25"));
}

static void turns(void)
{
    clean();
    value[1]['w' - 'a'] = 100;
    /* each turn has its own, and what followed them stays with what they were */
    CHECK(gives("each i in 1 ... 2\n  k = i * doc.w\n  half = k / 2\n  if i == 1\n    doc.a = half\n  else\n    doc.b = half\n[doc.a, doc.b]", "[50, 100]"));
    value[1]['w' - 'a'] = 200;
    CHECK(gives("[doc.a, doc.b]", "[100, 200]") && params == 0 && fails("k", "script.unknown", 1));
    /* one from outside is only one */
    CHECK(gives("last = 0\neach i in 1 ... 3\n  last = i\n  doc.c = last\ndoc.c", "3") && gives("last = 9\ndoc.c", "9") && params == 1);
    /* the variables of the host win: it was opened again, or undone */
    snprintf(param[0].f, 200, "4");
    CHECK(gives("[last, doc.c]", "[4, 4]"));
    script_env_free(&env);
    CHECK(gives("count(5, 6, by = 10)", "20") && fails("count(by = 1, 2)", "script.arguments", 1) && fails("abs(x = 2)", "script.arguments", 1));
    CHECK(gives("last = last! + 1\ndoc.c", "5"));
    /* kept without anybody following it, and forgotten with somebody who does */
    CHECK(gives("keep('title', 7)\nother.d = title * 2\nother.d", "14") && params == 2 && gives("title = 8\nother.d", "16"));
    CHECK(gives("forget('title')\nother.d", "16") && params == 1 && fails("title", "script.unknown", 1) && !strchr(formula[2][3], '@'));
}

int main(void)
{
    (void)by; (void)gone;
    values();
    wrong();
    follows();
    turns();
    StrBuf o = { 0 };
    CHECK(script_rename("@12 + \"@13\" + `@14 ${@15.name}@1`", same_, NULL, &o) && !strcmp(o.s, "@12 + \"@13\" + `@14 ${@15.name}@1`"));
    sb_free(&o);
    clean();
    return REPORT("script");
}
