/* The texts: each language has all of them, and all can be found. */
#include "core/json.h"
#include "doc/blend.h"
#include "doc/halo.h"
#include "doc/effects.h"
#include "doc/nib.h"
#include "doc/sway.h"
#include "doc/tip.h"
#include "i18n/lang.h"
#include "platform/fs.h"
#include "test.h"

static char *read(const char *code, size_t *n)
{
    char path[128];
    snprintf(path, sizeof path, "plugins/languages/%s/strings.json", code);
    return fs_read(path, n);
}

static bool known(const char *key)
{
    bool ok = strcmp(tr(key), key) != 0;
    if (!ok) printf("lang     there is no text for %s\n", key);
    return ok;
}

int main(void)
{
    static const char *const codes[] = { "en", "es", "pt-BR" };
    size_t n, m;
    char *en = read("en", &n), key[96];
    JsonDoc all, own;
    CHECK(en && json_parse(&all, en, n));
    for (int i = 0; i < COUNT(codes); i++) {
        char *s = read(codes[i], &m);
        CHECK(s && json_parse(&own, s, m) && lang_load(codes[i], s, m));
        int missing = 0, wrong = 0;
        json_each(j, all.root) missing += !json_get(own.root, j->key);
        json_each(j, own.root) wrong += strcmp(tr(j->key), j->str) != 0;
        CHECK(!missing);
        CHECK(!wrong);
        for (int k = 0; k < FX_KINDS; k++) {
            snprintf(key, sizeof key, "fx.%s", fx_info[k].id);
            CHECK(known(key));
            for (int v = 0; v < fx_info[k].values; v++) {
                snprintf(key, sizeof key, "fx.%s.%s", fx_info[k].id, fx_info[k].value[v].id);
                CHECK(known(key));
            }
        }
        for (int b = 0; b < BLEND_COUNT; b++) { snprintf(key, sizeof key, "blend.%s", blend_ids[b]); CHECK(known(key)); }
        for (int b = 0; b < EVEN_COUNT; b++) { snprintf(key, sizeof key, "halo.even.%s", even_ids[b]); CHECK(known(key)); }
        for (int b = 0; b < SWAYS; b++) { snprintf(key, sizeof key, "sway.%s", sway_ids[b]); CHECK(known(key)); }
        for (int b = 0; b < NIB_SHAPES; b++) { snprintf(key, sizeof key, "tip.%s", nib_shape_id(b)); CHECK(known(key)); }
        for (int b = 0; b < HALO_PRESETS; b++) { snprintf(key, sizeof key, "halo.%s", halo_preset_ids[b]); CHECK(known(key)); }
        json_free(&own);
        mem_free(s);
    }
    /* and with many more than there are */
    StrBuf b = { 0 };
    sb_printf(&b, "{");
    for (int i = 0; i < 5000; i++) sb_printf(&b, "%s\"k%d\": \"v%d\"", i ? "," : "", i, i);
    sb_printf(&b, "}");
    CHECK(lang_load("xx", b.s, b.n));
    int lost = 0;
    for (int i = 0; i < 5000; i++) { char v[16]; snprintf(key, sizeof key, "k%d", i); snprintf(v, sizeof v, "v%d", i); lost += strcmp(tr(key), v) != 0; }
    CHECK(!lost);
    sb_free(&b);
    json_free(&all);
    mem_free(en);
    return REPORT("lang");
}
