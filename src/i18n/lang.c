#include "i18n/lang.h"
#include "core/json.h"
#include "platform/resource.h"
#include "platform/win.h"

#define SLOTS 1024              /* a power of two, well above the number of texts */

typedef struct { JsonDoc doc; const Json *slot[SLOTS]; } Table;

static Table english, chosen;
static char code[16] = "en";

static bool fill(Table *t, const char *json, size_t n)
{
    JsonDoc d;
    if (!json_parse(&d, json, n)) return false;
    json_free(&t->doc);
    t->doc = d;
    memset(t->slot, 0, sizeof t->slot);
    int count = 0;
    json_each(j, d.root) {
        if (j->type != JSON_STR || ++count > SLOTS / 2) continue;
        u32 i = str_hash(j->key) & (SLOTS - 1);
        while (t->slot[i]) i = (i + 1) & (SLOTS - 1);
        t->slot[i] = j;
    }
    return true;
}

static const char *look(const Table *t, const char *key)
{
    for (u32 i = str_hash(key) & (SLOTS - 1); t->slot[i]; i = (i + 1) & (SLOTS - 1))
        if (!strcmp(t->slot[i]->key, key)) return t->slot[i]->str;
    return NULL;
}

const char *tr(const char *key)
{
    if (!english.doc.root) {
        size_t n;
        const char *en = resource_get("LANG_en", &n);
        if (!en || !fill(&english, en, n)) return key;
    }
    const char *s = look(&chosen, key);
    if (!s) s = look(&english, key);
    return s ? s : key;
}

bool lang_load(const char *c, const char *json, size_t n)
{
    if (!fill(&chosen, json, n)) return false;
    str_copy(code, sizeof code, c);
    return true;
}

const char *lang_code(void) { return code; }

const char *lang_of_system(void)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_SPANISH ? "es" : "en";
}
