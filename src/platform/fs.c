#include "platform/fs.h"
#include "platform/win.h"

char *fs_read(const char *path, size_t *n)
{
    wchar_t *w = utf8_to_wide(path);
    HANDLE f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    mem_free(w);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    char *data = NULL;
    if (GetFileSizeEx(f, &size) && size.QuadPart < 0x40000000) {
        DWORD got = 0;
        data = mem_alloc((size_t)size.QuadPart + 1);
        if (!ReadFile(f, data, (DWORD)size.QuadPart, &got, NULL) || got != (DWORD)size.QuadPart) {
            mem_free(data);
            data = NULL;
        } else if (n) *n = got;
    }
    CloseHandle(f);
    return data;
}

bool fs_write(const char *path, const void *data, size_t n)
{
    StrBuf tmp = { 0 };
    sb_printf(&tmp, "%s.%lu.tmp", path, GetCurrentThreadId());
    wchar_t *w = utf8_to_wide(path), *t = utf8_to_wide(tmp.s);
    sb_free(&tmp);
    bool ok = false;
    HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD put = 0;
        ok = WriteFile(f, data, (DWORD)n, &put, NULL) && put == n;
        CloseHandle(f);
        ok = ok && MoveFileExW(t, w, MOVEFILE_REPLACE_EXISTING);
        if (!ok) DeleteFileW(t);
    }
    mem_free(w);
    mem_free(t);
    return ok;
}

struct FsOut { HANDLE h; wchar_t *path, *tmp; u64 at; bool bad; };

FsOut *fs_out_open(const char *path)
{
    StrBuf tmp = { 0 };
    FsOut *f = mem_alloc(sizeof *f);
    sb_printf(&tmp, "%s.%lu.tmp", path, GetCurrentThreadId());
    f->path = utf8_to_wide(path);
    f->tmp = utf8_to_wide(tmp.s);
    sb_free(&tmp);
    f->h = CreateFileW(f->tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f->h != INVALID_HANDLE_VALUE) return f;
    mem_free(f->path);
    mem_free(f->tmp);
    mem_free(f);
    return NULL;
}

void fs_out_add(FsOut *f, const void *data, size_t n)
{
    const u8 *p = data;
    f->at += n;
    while (n && !f->bad) {
        DWORD put = 0, k = n > 1 << 26 ? 1 << 26 : (DWORD)n;
        f->bad = !WriteFile(f->h, p, k, &put, NULL) || put != k;
        p += k;
        n -= k;
    }
}

void fs_out_patch(FsOut *f, u64 at, const void *data, size_t n)
{
    LARGE_INTEGER to = { .QuadPart = (LONGLONG)at }, end = { .QuadPart = (LONGLONG)f->at };
    DWORD put = 0;
    f->bad = f->bad || !SetFilePointerEx(f->h, to, NULL, FILE_BEGIN) || !WriteFile(f->h, data, (DWORD)n, &put, NULL) || put != n
          || !SetFilePointerEx(f->h, end, NULL, FILE_BEGIN);
}

u64 fs_out_at(const FsOut *f) { return f->at; }

bool fs_out_close(FsOut *f, bool ok)
{
    ok = ok && !f->bad;
    CloseHandle(f->h);
    ok = ok && MoveFileExW(f->tmp, f->path, MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(f->tmp);
    mem_free(f->path);
    mem_free(f->tmp);
    mem_free(f);
    return ok;
}

bool fs_map(const char *path, FsMap *m)
{
    wchar_t *w = utf8_to_wide(path);
    HANDLE f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL), map = NULL;
    LARGE_INTEGER size = { 0 };
    mem_free(w);
    memset(m, 0, sizeof *m);
    if (f == INVALID_HANDLE_VALUE) return false;
    if (GetFileSizeEx(f, &size) && size.QuadPart) map = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL);
    CloseHandle(f);
    if (!map) return false;
    m->p = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(map);                   /* the view keeps it */
    m->n = (u64)size.QuadPart;
    return m->p != NULL;
}

void fs_unmap(FsMap *m) { if (m->p) UnmapViewOfFile(m->p); m->p = NULL; }

bool fs_exists(const char *path)
{
    wchar_t *w = utf8_to_wide(path);
    DWORD a = GetFileAttributesW(w);
    mem_free(w);
    return a != INVALID_FILE_ATTRIBUTES;
}

bool fs_mkdirs(const char *path)
{
    wchar_t *w = utf8_to_wide(path);
    for (wchar_t *p = w; *p; p++) if (*p == '/') *p = '\\';
    for (wchar_t *p = w + 1; *p; p++) {
        if (*p != '\\' || p[-1] == ':') continue;
        *p = 0;
        CreateDirectoryW(w, NULL);
        *p = '\\';
    }
    bool ok = CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
    mem_free(w);
    return ok;
}

bool fs_remove(const char *path)
{
    wchar_t *w = utf8_to_wide(path);
    bool ok = DeleteFileW(w);
    mem_free(w);
    return ok;
}

bool fs_remove_empty_dir(const char *path)
{
    wchar_t *w = utf8_to_wide(path);
    bool ok = RemoveDirectoryW(w);
    mem_free(w);
    return ok;
}

void fs_list(const char *path, FsList *out)
{
    StrBuf q = { 0 };
    sb_printf(&q, "%s\\*", path);
    wchar_t *w = utf8_to_wide(q.s);
    sb_free(&q);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(w, &fd);
    mem_free(w);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        FsEntry e;
        char *name = wide_to_utf8(fd.cFileName);
        str_copy(e.name, sizeof e.name, name);
        mem_free(name);
        e.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        vec_push(out, e);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

bool fs_path_is_safe(const char *s)
{
    if (!*s || *s == '/' || *s == '\\' || strlen(s) > 200) return false;
    for (const char *p = s; *p; p++) {
        if ((u8)*p < 0x20 || strchr(":*?\"<>|\\", *p)) return false;
        if (*p == '.' && p[1] == '.') return false;
    }
    return true;
}
