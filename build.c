/* The build of Iro. One C file, no build system:

       gcc build.c -o build.exe
       build.exe                release build of everything
       build.exe debug          with symbols and assertions, in build/debug
       build.exe app            only the program (also: plugins, tests, tools)
       build.exe test           builds the tests and runs them
       build.exe clean          removes what this script wrote

   It compiles what changed, on every processor, reading the dependencies that
   gcc writes next to each object. */
#ifndef UNICODE
#define UNICODE
#endif
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FILES 1024
#define MAX_CMD 32000

typedef struct { char *v[MAX_FILES]; int n; } List;

static bool debug;
static char out[64];            /* build/release or build/debug */
static const char *cc = "gcc";
static int failed, compiled;

static const char *WARN = "-std=c99 -Wall -Wextra -Wpedantic -Wshadow -Wno-missing-field-initializers -fno-strict-aliasing";
static const char *DEFS = "-D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DCOBJMACROS -DUNICODE -D_UNICODE";
static const char *LIBS = "-luser32 -lgdi32 -ldwmapi -lwinhttp -lpdh -ld3d11 -ldxgi -ldxguid -luuid -lole32 -lntdll -lsynchronization -ladvapi32 -lshell32 -lpowrprof";

/* ---- helpers ---- */

static char *fmt(const char *f, ...)
{
    static char buf[MAX_CMD];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return _strdup(buf);
}

static void add(List *l, char *s)
{
    if (l->n == MAX_FILES) { fputs("too many files\n", stderr); exit(1); }
    l->v[l->n++] = s;
}

static bool ends(const char *s, const char *e)
{
    size_t a = strlen(s), b = strlen(e);
    return a >= b && !strcmp(s + a - b, e);
}

static ULONGLONG mtime(const char *p)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExA(p, GetFileExInfoStandard, &d)) return 0;
    return (ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
}

static void mkdirs(const char *path)
{
    char b[MAX_PATH];
    snprintf(b, sizeof b, "%s", path);
    for (char *p = b; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        CreateDirectoryA(b, NULL);
        *p = '/';
    }
    CreateDirectoryA(b, NULL);
}

static void mkparent(const char *file)
{
    char b[MAX_PATH];
    snprintf(b, sizeof b, "%s", file);
    char *s = strrchr(b, '/');
    if (s) { *s = 0; mkdirs(b); }
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void walk(const char *dir, const char *ext, bool deep, List *l)
{
    WIN32_FIND_DATAA d;
    char *q = fmt("%s/*", dir);
    HANDLE h = FindFirstFileA(q, &d);
    int first = l->n;
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == '.') continue;
        char *p = fmt("%s/%s", dir, d.cFileName);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (deep) walk(p, ext, deep, l); }
        else if (ends(p, ext)) add(l, p);
    } while (FindNextFileA(h, &d));
    FindClose(h);
    qsort(l->v + first, (size_t)(l->n - first), sizeof *l->v, by_name);
}

static HANDLE spawn(char *cmd)
{
    STARTUPINFOA si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "cannot run: %.120s\n", cmd);
        return NULL;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static void run(char *cmd)
{
    HANDLE h = spawn(cmd);
    DWORD code = 1;
    if (h) {
        WaitForSingleObject(h, INFINITE);
        GetExitCodeProcess(h, &code);
        CloseHandle(h);
    }
    if (code) { fprintf(stderr, "failed: %.200s\n", cmd); exit(1); }
}

static void write_if_changed(const char *path, const char *text)
{
    FILE *f = fopen(path, "rb");
    size_t n = strlen(text);
    if (f) {
        char *old = calloc(1, n + 2);
        size_t got = fread(old, 1, n + 1, f);
        fclose(f);
        bool same = got == n && !memcmp(old, text, n);
        free(old);
        if (same) return;
    }
    mkparent(path);
    if (!(f = fopen(path, "wb"))) { fprintf(stderr, "cannot write %s\n", path); exit(1); }
    fwrite(text, 1, n, f);
    fclose(f);
}

/* ---- compiling ---- */

/* An object is old when anything named in its .d file is newer. */
static bool stale(const char *obj)
{
    ULONGLONG t = mtime(obj);
    if (!t) return true;
    char *dep = fmt("%.*s.d", (int)strlen(obj) - 2, obj);
    FILE *f = fopen(dep, "rb");
    if (!f) return true;
    static char text[1 << 18];
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    char *p = strstr(text, ": ");
    if (!p) return true;
    for (p = strtok(p + 2, " \r\n"); p; p = strtok(NULL, " \r\n"))
        if (strcmp(p, "\\") && mtime(p) > t) return true;
    return mtime("build.exe") > t && mtime("build.c") > t;
}

typedef struct { HANDLE h[64]; int n, max; } Slots;

static void reap(Slots *s, int until)
{
    while (s->n > until) {
        DWORD i = WaitForMultipleObjects((DWORD)s->n, s->h, FALSE, INFINITE) - WAIT_OBJECT_0;
        if (i >= (DWORD)s->n) exit(1);
        DWORD code = 1;
        GetExitCodeProcess(s->h[i], &code);
        CloseHandle(s->h[i]);
        if (code) failed++;
        s->h[i] = s->h[--s->n];
    }
}

static char *object_of(const char *src) { return fmt("%s/obj/%.*s.o", out, (int)strlen(src) - 2, src); }

static void compile(const List *src, const char *flags, List *objs)
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    Slots s = { .max = (int)si.dwNumberOfProcessors > 60 ? 60 : (int)si.dwNumberOfProcessors };
    for (int i = 0; i < src->n; i++) {
        char *obj = object_of(src->v[i]);
        add(objs, obj);
        if (!stale(obj)) continue;
        mkparent(obj);
        reap(&s, s.max - 1);
        printf("  %s\n", src->v[i]);
        fflush(stdout);
        char *cmd = fmt("%s -c %s %s %s -Isrc -Isdk -Ibuild/gen -MMD %s -o %s", cc, WARN, DEFS, flags, src->v[i], obj);
        HANDLE h = spawn(cmd);
        if (!h) { failed++; break; }
        s.h[s.n++] = h;
        compiled++;
    }
    reap(&s, 0);
    if (failed) { fprintf(stderr, "%d file(s) did not compile\n", failed); exit(1); }
}

/* With slots, it links while others do; without them, it waits. */
static void link_with(const char *target, const List *objs, const char *extra, Slots *slots)
{
    ULONGLONG t = mtime(target);
    bool old = !t;
    for (int i = 0; i < objs->n && !old; i++) old = mtime(objs->v[i]) > t;
    if (!old) return;
    mkparent(target);
    char *rsp = fmt("%s.rsp", target);
    FILE *f = fopen(rsp, "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", rsp); exit(1); }
    for (int i = 0; i < objs->n; i++) fprintf(f, "%s\n", objs->v[i]);
    fclose(f);
    printf("  -> %s\n", target);
    fflush(stdout);
    char *cmd = fmt("%s @%s -o %s -static %s %s %s", cc, rsp, target, debug ? "" : "-s -Wl,--gc-sections", extra, LIBS);
    if (!slots) { run(cmd); return; }
    reap(slots, slots->max - 1);
    HANDLE h = spawn(cmd);
    if (h) slots->h[slots->n++] = h; else failed++;
}

static void link_to(const char *target, const List *objs, const char *extra) { link_with(target, objs, extra, NULL); }

static const char *flags(void)
{
    return debug ? "-g -O1 -DIRO_DEBUG" : "-O2 -ffunction-sections -fdata-sections -DNDEBUG";
}

/* ---- targets ---- */

static void build_tool(const char *name)
{
    static const char *shared[] = {
        "src/core/base.c", "src/core/str.c", "src/core/json.c", "src/core/sha256.c",
        "src/platform/fs.c", "src/gfx/path.c", "src/gfx/raster.c", "src/gfx/svg.c", NULL
    };
    List src = { 0 }, objs = { 0 };
    add(&src, fmt("tools/%s.c", name));
    for (int i = 0; shared[i]; i++) add(&src, _strdup(shared[i]));
    compile(&src, flags(), &objs);
    link_to(fmt("%s/tools/%s.exe", out, name), &objs, "");
}

static void build_tools(void)
{
    build_tool("mkicon");
    build_tool("mkshader");
    build_tool("mkindex");
    build_tool("uidrive");
}

static void generate(void)
{
    mkdirs("build/gen");
    build_tool("mkicon");
    build_tool("mkshader");
    if (mtime("assets/iro.svg") > mtime("build/gen/iro.ico"))
        run(fmt("%s/tools/mkicon.exe assets/iro.svg build/gen/iro.ico", out));
    if (mtime("src/render/d3d11/ui.hlsl") > mtime("build/gen/shaders.h"))
        run(fmt("%s/tools/mkshader.exe src/render/d3d11/ui.hlsl build/gen/shaders.h", out));
}

/* Icons, languages and the theme that go inside the program. */
static char *resources(void)
{
    static char rc[1 << 16];
    size_t n = 0;
    List deps = { 0 };
#define RC(...) (n += (size_t)snprintf(rc + n, sizeof rc - n, __VA_ARGS__))
    char ver[32] = "0.0.0";
    FILE *vf = fopen("src/app/version.h", "rb");
    if (vf) {
        char line[256];
        while (fgets(line, sizeof line, vf)) sscanf(line, "#define IRO_VERSION \"%31[^\"]\"", ver);
        fclose(vf);
    }
    int a = 0, b = 0, c = 0;
    sscanf(ver, "%d.%d.%d", &a, &b, &c);
    RC("#include <windows.h>\n1 ICON \"build/gen/iro.ico\"\n");
    RC("1 VERSIONINFO\nFILEVERSION %d,%d,%d,0\nPRODUCTVERSION %d,%d,%d,0\nBEGIN\n BLOCK \"StringFileInfo\"\n BEGIN\n"
       "  BLOCK \"040904b0\"\n  BEGIN\n   VALUE \"ProductName\", \"Iro\"\n   VALUE \"FileDescription\", \"Iro\"\n"
       "   VALUE \"FileVersion\", \"%s\"\n   VALUE \"ProductVersion\", \"%s\"\n   VALUE \"LegalCopyright\", \"MIT\"\n"
       "  END\n END\n BLOCK \"VarFileInfo\"\n BEGIN\n  VALUE \"Translation\", 0x409, 1200\n END\nEND\n", a, b, c, a, b, c, ver, ver);
    RC("LOGO RCDATA \"assets/iro.svg\"\n");
    add(&deps, "assets/iro.svg");
    RC("BROTLI_WORDS RCDATA \"assets/brotli-words.bin\"\n");
    add(&deps, "assets/brotli-words.bin");
    List icons = { 0 };
    walk("assets/icons", ".svg", false, &icons);
    for (int i = 0; i < icons.n; i++) {
        const char *name = strrchr(icons.v[i], '/') + 1;
        RC("ICON_%.*s RCDATA \"%s\"\n", (int)strlen(name) - 4, name, icons.v[i]);
        add(&deps, icons.v[i]);
    }
    static const char *embedded[][2] = {
        { "LANG_en", "plugins/languages/en/strings.json" },
        { "LANG_es", "plugins/languages/es/strings.json" },
        { "THEME_iro_dark", "plugins/themes/iro-dark/theme.json" },
        { "INFO_en", "plugins/languages/en/plugin.json" },
        { "INFO_es", "plugins/languages/es/plugin.json" },
        { "INFO_iro_dark", "plugins/themes/iro-dark/plugin.json" },
    };
    for (int i = 0; i < 6; i++) {
        RC("%s RCDATA \"%s\"\n", embedded[i][0], embedded[i][1]);
        add(&deps, _strdup(embedded[i][1]));
    }
#undef RC
    for (char *p = strstr(rc, "ICON_"); p; p = strstr(p + 1, "ICON_"))
        for (char *q = p; *q != ' '; q++) if (*q == '-') *q = '_';
    write_if_changed("build/gen/iro.rc", rc);
    add(&deps, "build/gen/iro.rc");
    add(&deps, "build/gen/iro.ico");
    char *obj = fmt("%s/obj/iro_rc.o", out);
    bool old = false;
    for (int i = 0; i < deps.n; i++) old |= mtime(deps.v[i]) > mtime(obj);
    if (old) {
        mkparent(obj);
        printf("  build/gen/iro.rc\n");
        run(fmt("windres build/gen/iro.rc -O coff -o %s", obj));
    }
    return obj;
}

static void build_app(List *objs)
{
    generate();
    List src = { 0 };
    walk("src", ".c", true, &src);
    compile(&src, flags(), objs);
    add(objs, resources());
    link_to(fmt("%s/Iro.exe", out), objs, "-mwindows");
}

static void build_plugins(void)
{
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA("plugins/extensions/*", &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == '.' || !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        List src = { 0 }, objs = { 0 };
        walk(fmt("plugins/extensions/%s", d.cFileName), ".c", true, &src);
        if (!src.n) continue;
        compile(&src, flags(), &objs);
        link_to(fmt("%s/plugins/%s.dll", out, d.cFileName), &objs, "-shared");
    } while (FindNextFileA(h, &d));
    FindClose(h);
}

/* Each file in tests is a program linked with everything but main. */
static void build_tests(const List *app)
{
    List tests = { 0 }, compiled_tests = { 0 };
    Slots s = { .max = 8 };
    walk("tests", ".c", false, &tests);
    compile(&tests, flags(), &compiled_tests);
    for (int i = 0; i < tests.n; i++) {
        List objs = { 0 };
        add(&objs, compiled_tests.v[i]);
        for (int k = 0; k < app->n; k++) if (!ends(app->v[k], "/src/main.o")) add(&objs, app->v[k]);
        const char *name = strrchr(tests.v[i], '/') + 1;
        link_with(fmt("%s/tests/%.*s.exe", out, (int)strlen(name) - 2, name), &objs, "", &s);
    }
    reap(&s, 0);
    if (failed) { fputs("the tests did not link\n", stderr); exit(1); }
}

/* All at once; each says how it went. */
static void run_tests(void)
{
    List exe = { 0 };
    Slots s = { .max = 60 };
    walk(fmt("%s/tests", out), ".exe", false, &exe);
    fflush(stdout);
    for (int i = 0; i < exe.n && s.n < s.max; i++) {
        for (char *p = exe.v[i]; *p; p++) if (*p == '/') *p = '\\';
        HANDLE h = spawn(exe.v[i]);
        if (h) s.h[s.n++] = h; else failed++;
    }
    reap(&s, 0);
    if (failed) { fprintf(stderr, "%d test(s) failed\n", failed); exit(1); }
}

static void clean(const char *dir)
{
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA(fmt("%s/*", dir), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..")) continue;
        char *p = fmt("%s/%s", dir, d.cFileName);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) clean(p);
        else DeleteFileA(p);
    } while (FindNextFileA(h, &d));
    FindClose(h);
    RemoveDirectoryA(dir);
}

int main(int argc, char **argv)
{
    bool app = false, plugins = false, tests = false, tools = false, test = false;
    if (getenv("CC")) cc = getenv("CC");
    if (!mtime("build.c") || !mtime("src/main.c")) { fputs("run it from the root of the repository\n", stderr); return 1; }
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "debug")) debug = true;
        else if (!strcmp(argv[i], "release")) debug = false;
        else if (!strcmp(argv[i], "app")) app = true;
        else if (!strcmp(argv[i], "plugins")) plugins = true;
        else if (!strcmp(argv[i], "tests")) tests = true;
        else if (!strcmp(argv[i], "tools")) tools = true;
        else if (!strcmp(argv[i], "test")) test = tests = true;
        else if (!strcmp(argv[i], "clean")) { clean("build"); return 0; }
        else { fprintf(stderr, "unknown: %s\n", argv[i]); return 1; }
    }
    if (!app && !plugins && !tests && !tools) app = plugins = tests = tools = true;
    snprintf(out, sizeof out, "build/%s", debug ? "debug" : "release");
    ULONGLONG t0 = GetTickCount64();
    List objs = { 0 };
    if (app || tests) build_app(&objs);
    if (tools) build_tools();
    if (plugins) build_plugins();
    if (tests) build_tests(&objs);
    printf("%s: %d compiled, %.1f s\n", out, compiled, (double)(GetTickCount64() - t0) / 1000);
    if (test) run_tests();
    return 0;
}
