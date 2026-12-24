/* plugin.json, and each entry of the catalog, which is one with its files. */
#include "addons/addons.h"
#include "core/json.h"
#include "platform/fs.h"

static const char *const types[ADDON_TYPES] = { "language", "theme", "extension" };
static const char *const folders[ADDON_TYPES] = { "languages", "themes", "extensions" };

const char *addon_type_folder(AddonType t) { return folders[t]; }

static bool good_id(const char *s)
{
    if (!*s) return false;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-')) return false;
    return true;
}

/* out->id stays empty when something in it is not right. */
void addon_from(const void *json, Addon *a)
{
    const Json *j = json;
    const char *type = json_str(j, "type", ""), *id = json_str(j, "id", ""), *entry = json_str(j, "entry", "");
    memset(a, 0, sizeof *a);
    a->type = ADDON_TYPES;
    for (int i = 0; i < ADDON_TYPES; i++) if (!strcmp(type, types[i])) a->type = (AddonType)i;
    if (a->type == ADDON_TYPES || !good_id(id) || strlen(id) >= sizeof a->id || !fs_path_is_safe(entry) || json_num(j, "api", 0) != 1) return;
    str_copy(a->name, sizeof a->name, json_str(j, "name", id));
    str_copy(a->author, sizeof a->author, json_str(j, "author", ""));
    str_copy(a->version, sizeof a->version, json_str(j, "version", "0"));
    str_copy(a->entry, sizeof a->entry, entry);
    str_copy(a->locale, sizeof a->locale, json_str(j, "locale", id));
    str_copy(a->icon, sizeof a->icon, json_str(j, "icon", ""));
    if (a->icon[0] && a->icon[0] != 'M') a->icon[0] = 0;
    const Json *about = json_get(j, "description");
    str_copy(a->about[0], sizeof a->about[0], json_str(about, "en", json_str(j, "description", "")));
    str_copy(a->about[1], sizeof a->about[1], json_str(about, "es", a->about[0]));
    int k = 0;
    json_each(p, json_get(j, "preview")) if (k < 5 && p->type == JSON_STR) parse_hex_color(p->str, &a->preview[k++]);
    json_each(f, json_get(j, "files")) {
        AddonFile n = { 0 };
        str_copy(n.path, sizeof n.path, json_str(f, "path", ""));
        str_copy(n.url, sizeof n.url, json_str(f, "url", ""));
        str_copy(n.sha256, sizeof n.sha256, json_str(f, "sha256", ""));
        n.size = (u32)fclamp((float)json_num(f, "size", 0), 0, 1 << 28);
        if (!fs_path_is_safe(n.path) || !n.url[0] || strlen(n.sha256) != 64) { vec_free(&a->files); return; }
        vec_push(&a->files, n);
    }
    a->enabled = true;
    str_copy(a->id, sizeof a->id, id);
}

bool addon_parse(const char *text, size_t n, Addon *out)
{
    JsonDoc d;
    if (!json_parse(&d, text, n)) return false;
    addon_from(d.root, out);
    json_free(&d);
    return out->id[0] != 0;
}
