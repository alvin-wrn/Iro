#include "app/config.h"
#include "canvas/assist.h"
#include "core/json.h"
#include "dock/dock.h"
#include "panels/swatches.h"
#include "platform/fs.h"
#include "ui/values.h"

Config config = { .language = "en", .theme = "iro-dark" };

static const char *const modes[MODE_COUNT] = { "auto", "dedicated", "integrated", "cpu" };
/* Raised when the panels change so much that an old arrangement makes no sense. */
#define LAYOUT 2

static char folder[512];
static VEC(char *) disabled;
static JsonDoc doc;

const char *config_addons(void)
{
    static char s[540];
    snprintf(s, sizeof s, "%s\\plugins", folder);
    return s;
}

void config_file(const char *name, char *out, size_t cap) { snprintf(out, cap, "%s\\%s", folder, name); }

static void path(StrBuf *b) { sb_printf(b, "%s/config.json", folder); }

void config_load(const char *dir)
{
    if (dir) str_copy(folder, sizeof folder, dir);
    else {
        wchar_t w[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"APPDATA", w, MAX_PATH);
        char *s = wide_to_utf8(n && n < MAX_PATH ? w : L".");
        snprintf(folder, sizeof folder, "%s\\Iro", s);
        mem_free(s);
    }
    StrBuf p = { 0 };
    size_t n;
    path(&p);
    char *text = fs_read(p.s, &n);
    sb_free(&p);
    if (!text || !json_parse(&doc, text, n)) { mem_free(text); return; }
    mem_free(text);
    const Json *j = doc.root, *w = json_get(j, "window");
    config.ready = json_bool(j, "ready", false);
    str_copy(config.language, sizeof config.language, json_str(j, "language", "en"));
    str_copy(config.theme, sizeof config.theme, json_str(j, "theme", "iro-dark"));
    for (int i = 0; i < MODE_COUNT; i++) if (!strcmp(json_str(j, "render", "auto"), modes[i])) config.render = (RenderMode)i;
    config.window = (Placement){ (int)json_num(w, "x", 0), (int)json_num(w, "y", 0), (int)json_num(w, "w", 0), (int)json_num(w, "h", 0), json_bool(w, "maximized", false) };
    assist_load(json_get(j, "assist"));
    swatches = (Swatches){ json_bool(j, "swatches", false), (int)json_num(j, "harmony", 0) };
    json_each(d, json_get(j, "disabled")) if (d->type == JSON_STR) vec_push(&disabled, mem_strdup(d->str));
    json_each(f, json_get(j, "folded")) if (f->type == JSON_STR) section_fold(f->str, true);
}

void config_apply_layout(void)
{
    if (json_num(doc.root, "layoutVersion", 1) >= LAYOUT) dock_load(json_get(doc.root, "layout")); else dock_default();
    json_free(&doc);
}

void config_save(void)
{
    JsonOut w = { 0 };
    StrBuf p = { 0 };
    jw_begin(&w, NULL, '{');
    jw_bool(&w, "ready", config.ready);
    jw_str(&w, "language", config.language);
    jw_str(&w, "theme", config.theme);
    jw_str(&w, "render", modes[config.render]);
    jw_begin(&w, "window", '{');
    jw_num(&w, "x", config.window.x);
    jw_num(&w, "y", config.window.y);
    jw_num(&w, "w", config.window.w);
    jw_num(&w, "h", config.window.h);
    jw_bool(&w, "maximized", config.window.maximized);
    jw_end(&w, '}');
    jw_begin(&w, "disabled", '[');
    for (int i = 0; i < disabled.n; i++) jw_str(&w, NULL, disabled.v[i]);
    jw_end(&w, ']');
    jw_begin(&w, "folded", '[');
    for (int i = 0; i < sections_folded(); i++) jw_str(&w, NULL, section_folded(i));
    jw_end(&w, ']');
    assist_save(&w, "assist");
    jw_bool(&w, "swatches", swatches.on);
    jw_num(&w, "harmony", swatches.harmony);
    jw_num(&w, "layoutVersion", LAYOUT);
    dock_save(&w, "layout");
    jw_end(&w, '}');
    fs_mkdirs(folder);
    path(&p);
    fs_write(p.s, w.sb.s, w.sb.n);
    sb_free(&p);
    sb_free(&w.sb);
}

bool config_is_disabled(const char *id)
{
    for (int i = 0; i < disabled.n; i++) if (!strcmp(disabled.v[i], id)) return true;
    return false;
}

void config_set_disabled(const char *id, bool on)
{
    for (int i = disabled.n - 1; i >= 0; i--)
        if (!strcmp(disabled.v[i], id)) { mem_free(disabled.v[i]); vec_remove(&disabled, i); }
    if (on) vec_push(&disabled, mem_strdup(id));
}
