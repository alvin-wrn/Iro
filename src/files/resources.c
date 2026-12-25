#include "files/resources.h"
#include "core/deflate.h"
#include "platform/win.h"

static SRWLOCK lock = SRWLOCK_INIT;
static MovedVec where;

void resource_where(const Project *p, const Resource *r, char *out, size_t cap)
{
    str_copy(out, cap, r->path);
    AcquireSRWLockShared(&lock);
    for (int i = 0; i < where.n; i++)
        if (where.v[i].project == p->id && !_stricmp(where.v[i].from, r->path)) str_copy(out, cap, where.v[i].to);
    ReleaseSRWLockShared(&lock);
}

void resources_moved(MovedVec *v)
{
    AcquireSRWLockExclusive(&lock);
    for (int i = 0; i < v->n; i++) {
        int k = 0;
        while (k < where.n && (where.v[k].project != v->v[i].project || _stricmp(where.v[k].from, v->v[i].from))) k++;
        if (k < where.n) where.v[k] = v->v[i]; else vec_push(&where, v->v[i]);
    }
    ReleaseSRWLockExclusive(&lock);
    vec_free(v);
}

/* ---- one inside an archive ---- */

typedef struct { FsMap m; ZipEntry e; } Inside;

static bool inside(const char *path, Inside *o)
{
    const char *bar = strchr(path, '|');
    char archive[520];
    if (!bar) return false;
    str_copy(archive, sizeof archive, path);
    archive[bar - path] = 0;
    if (!fs_map(archive, &o->m)) return false;
    ZipList list = { 0 };
    bool found = false;
    if (zip_list(&o->m, &list))
        for (int i = 0; i < list.n && !found; i++) if (!strcmp(list.v[i].name, bar + 1)) { o->e = list.v[i]; found = true; }
    vec_free(&list);
    if (!found) fs_unmap(&o->m);
    return found;
}

bool resource_view(const char *path, ResourceView *v)
{
    memset(v, 0, sizeof *v);
    Inside in_;
    if (!strchr(path, '|')) {
        if (!fs_map(path, &v->map)) return false;
        v->p = v->map.p;
        v->n = (size_t)v->map.n;
        return true;
    }
    if (!inside(path, &in_)) return false;
    v->map = in_.m;
    v->n = (size_t)in_.e.size;
    const u8 *p = zip_data(&in_.m, &in_.e);
    if (p && !in_.e.deflated) { v->p = p; return true; }
    if (p && in_.e.size < 1u << 31) {
        v->p = v->own = mem_alloc(v->n + 1);
        if (inflate_exact(v->own, v->n, p, (size_t)in_.e.packed)) return true;
    }
    resource_unview(v);
    return false;
}

void resource_unview(ResourceView *v)
{
    fs_unmap(&v->map);
    mem_free(v->own);
    memset(v, 0, sizeof *v);
}

bool resource_extract(const char *from, const char *to)
{
    if (!strchr(from, '|')) {
        wchar_t *a = utf8_to_wide(from), *b = utf8_to_wide(to);
        bool ok = CopyFileW(a, b, TRUE) != 0;           /* never over another */
        mem_free(a);
        mem_free(b);
        return ok;
    }
    Inside in_;
    if (fs_exists(to) || !inside(from, &in_)) return false;
    bool ok = zip_extract(&in_.m, &in_.e, to);
    fs_unmap(&in_.m);
    return ok;
}

bool resource_exists(const Project *p, const Resource *r)
{
    char s[520];
    Inside in_;
    resource_where(p, r, s, sizeof s);
    if (!strchr(s, '|')) return fs_exists(s);
    if (!inside(s, &in_)) return false;
    fs_unmap(&in_.m);
    return true;
}

/* ---- saving ---- */

static void note(MovedVec *v, const Project *p, const Resource *r, const char *to)
{
    Moved m = { .project = p->id };
    str_copy(m.from, sizeof m.from, r->path);
    str_copy(m.to, sizeof m.to, to);
    vec_push(v, m);
}

int resources_to_folder(const Project *p, const char *folder, char (*rel)[520], MovedVec *moved)
{
    int missing = 0;
    size_t n = strlen(folder);
    for (int i = 0; i < p->res.n; i++) {
        const Resource *r = &p->res.v[i];
        char from[520], dir[520], to[700];
        resource_where(p, r, from, sizeof from);
        str_copy(rel[i], sizeof rel[i], from);
        if (!_strnicmp(from, folder, n) && from[n] == '\\' && !strchr(from, '|')) {     /* it lives here */
            str_copy(rel[i], sizeof rel[i], from + n + 1);
            for (char *s = rel[i]; *s; s++) if (*s == '\\') *s = '/';
            missing += !fs_exists(from);
            continue;
        }
        snprintf(dir, sizeof dir, "%s\\%s", folder, resource_folders[r->kind]);
        fs_mkdirs(dir);
        const char *dot = strrchr(r->name, '.');
        int stem = dot ? (int)(dot - r->name) : (int)strlen(r->name);
        snprintf(to, sizeof to, "%s\\%s", dir, r->name);
        for (int k = 2; fs_exists(to) && k < 1000; k++) snprintf(to, sizeof to, "%s\\%.*s %d%s", dir, stem, r->name, k, dot ? dot : "");
        if (strlen(to) >= sizeof rel[i] || !resource_extract(from, to)) { missing++; continue; }
        note(moved, p, r, to);
        snprintf(rel[i], sizeof rel[i], "%s/%s", resource_folders[r->kind], strrchr(to, '\\') + 1);
    }
    return missing;
}

int resources_to_zip(const Project *p, ZipOut *z, const char *path, char (*rel)[520], MovedVec *moved)
{
    int missing = 0;
    for (int i = 0; i < p->res.n; i++) {
        const Resource *r = &p->res.v[i];
        char from[520], to[700];
        Inside in_;
        bool ok;
        resource_where(p, r, from, sizeof from);
        snprintf(rel[i], sizeof rel[i], "%s/%s", resource_folders[r->kind], r->name);
        if (strchr(from, '|')) {
            if ((ok = inside(from, &in_))) { ok = zip_copy(z, rel[i], &in_.m, &in_.e); fs_unmap(&in_.m); }
        } else ok = zip_file(z, rel[i], from);
        if (!ok) { missing++; str_copy(rel[i], sizeof rel[i], from); continue; }
        snprintf(to, sizeof to, "%s|%s", path, rel[i]);
        note(moved, p, r, to);
    }
    return missing;
}