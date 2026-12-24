/* mkindex <folder with the DLLs> [local]
   Checks every add-on of plugins/ and writes plugins/index.json, the catalog.

   With "local", the DLLs are named as they are in that folder, for a catalog that
   is read from the disk (IRO_CATALOG); it is written there and not in plugins/. */
#include "core/json.h"
#include "core/sha256.h"
#include "platform/fs.h"

#define RELEASE "https://github.com/alvin-wrn/Iro/releases/download/plugins/"

static int problems;
static void problem(const char *where, const char *what) { fprintf(stderr, "%s: %s\n", where, what); problems++; }

static void copy(JsonOut *w, const char *key, const Json *j)
{
    if (j->type == JSON_STR) jw_str(w, key, j->str);
    else if (j->type == JSON_NUM) jw_num(w, key, j->num);
    else if (j->type == JSON_BOOL) jw_bool(w, key, j->num != 0);
    else if (j->type == JSON_ARR || j->type == JSON_OBJ) {
        bool arr = j->type == JSON_ARR;
        jw_begin(w, key, arr ? '[' : '{');
        json_each(c, j) copy(w, arr ? NULL : c->key, c);
        jw_end(w, arr ? ']' : '}');
    }
}

static void file(JsonOut *w, const char *path, const char *url, const char *disk, bool text)
{
    size_t n;
    char hex[65], *data = fs_read(disk, &n);
    if (!data) { problem(disk, "missing"); return; }
    if (text && memchr(data, '\r', n)) problem(disk, "has CR LF line ends: its checksum would not be the one of the repository");
    sha256_hex(data, n, hex);
    jw_begin(w, NULL, '{');
    jw_str(w, "path", path);
    jw_str(w, "url", url);
    jw_str(w, "sha256", hex);
    jw_num(w, "size", (double)n);
    jw_end(w, '}');
    mem_free(data);
}

static int by_name(const void *a, const void *b) { return strcmp(((const FsEntry *)a)->name, ((const FsEntry *)b)->name); }

/* Every language must have the texts of English, and no others. */
static void check_language(const char *path)
{
    size_t n, m;
    JsonDoc en, other;
    char *a = fs_read("plugins/languages/en/strings.json", &n), *b = fs_read(path, &m);
    if (!a || !b || !json_parse(&en, a, n)) { problem(path, "cannot be read"); return; }
    if (!json_parse(&other, b, m)) { problem(path, "is not JSON"); return; }
    json_each(k, en.root) if (!json_get(other.root, k->key)) problem(path, k->key);
    json_each(k, other.root) if (!json_get(en.root, k->key)) problem(path, k->key);
    json_free(&en);
    json_free(&other);
    mem_free(a);
    mem_free(b);
}

int main(int argc, char **argv)
{
    static const char *const kinds[3][2] = { { "languages", "language" }, { "themes", "theme" }, { "extensions", "extension" } };
    bool local = argc == 3 && !strcmp(argv[2], "local");
    if (argc < 2) { fputs("mkindex <folder with the DLLs> [local]\n", stderr); return 1; }
    JsonOut w = { 0 };
    jw_begin(&w, NULL, '{');
    jw_num(&w, "schema", 1);
    jw_begin(&w, "plugins", '[');
    for (int k = 0; k < 3; k++) {
        FsList list = { 0 };
        char dir[300], path[700], url[640], disk[700];
        snprintf(dir, sizeof dir, "plugins/%s", kinds[k][0]);
        fs_list(dir, &list);
        qsort(list.v, (size_t)list.n, sizeof *list.v, by_name);
        for (int i = 0; i < list.n; i++) {
            const char *name = list.v[i].name;
            JsonDoc d;
            size_t n;
            if (!list.v[i].dir) continue;
            snprintf(path, sizeof path, "%s/%s/plugin.json", dir, name);
            char *text = fs_read(path, &n);
            if (!text || !json_parse(&d, text, n)) { problem(path, "missing or broken"); continue; }
            const char *entry = json_str(d.root, "entry", "");
            if (strcmp(json_str(d.root, "id", ""), name)) problem(path, "id is not the name of the folder");
            if (strcmp(json_str(d.root, "type", ""), kinds[k][1])) problem(path, "type is not that of the folder");
            if (!fs_path_is_safe(entry)) problem(path, "entry");
            jw_begin(&w, NULL, '{');
            json_each(c, d.root) copy(&w, c->key, c);
            jw_begin(&w, "files", '[');
            snprintf(url, sizeof url, "%s/%s/plugin.json", kinds[k][0], name);
            snprintf(disk, sizeof disk, "plugins/%s", url);
            file(&w, "plugin.json", url, disk, true);
            if (k == 2) {
                snprintf(disk, sizeof disk, "%s/%s", argv[1], entry);
                if (local) snprintf(url, sizeof url, "%s", entry);
                else snprintf(url, sizeof url, RELEASE "%s-%s.dll", name, json_str(d.root, "version", "0"));
            } else {
                snprintf(url, sizeof url, "%s/%s/%s", kinds[k][0], name, entry);
                snprintf(disk, sizeof disk, "plugins/%s", url);
                if (k == 0) check_language(disk);
            }
            file(&w, entry, url, disk, k != 2);
            jw_end(&w, ']');
            jw_end(&w, '}');
            mem_free(text);
            if (local) {        /* the text files go beside it too */
                const char *files[2] = { "plugin.json", k == 2 ? NULL : entry };
                for (int f = 0; f < 2 && files[f]; f++) {
                    snprintf(disk, sizeof disk, "%s/%s/%s", dir, name, files[f]);
                    snprintf(path, sizeof path, "%s/%s/%s", argv[1], kinds[k][0], name);
                    fs_mkdirs(path);
                    snprintf(path, sizeof path, "%s/%s/%s/%s", argv[1], kinds[k][0], name, files[f]);
                    if ((text = fs_read(disk, &n)) != NULL) fs_write(path, text, n);
                    mem_free(text);
                }
            }
            json_free(&d);
        }
        vec_free(&list);
    }
    jw_end(&w, ']');
    jw_end(&w, '}');
    if (problems) { fprintf(stderr, "%d problem(s)\n", problems); return 1; }
    char out[700];
    snprintf(out, sizeof out, "%s/index.json", local ? argv[1] : "plugins");
    return fs_write(out, w.sb.s, w.sb.n) ? 0 : 1;
}
